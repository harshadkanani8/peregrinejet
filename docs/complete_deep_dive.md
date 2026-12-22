# PeregrineJet: Complete Deep-Dive Guide (Architecture, Design & Working Flow)

This document is a **complete, end-to-end technical reference** explaining how **PeregrineJet** works internally—every layer, header, data structure, state machine, security check, and runtime flow.

---

## Table of Contents

1. [Design Philosophy & Core Principles](#1-design-philosophy--core-principles)
2. [5-Layer Sans-I/O Architecture](#2-5-layer-sans-io-architecture)
3. [Complete Module-by-Module Breakdown (All 21 Headers)](#3-complete-module-by-module-breakdown)
4. [End-to-End Working Flow (Step-by-Step Trace)](#4-end-to-end-working-flow-step-by-step-trace)
5. [Deep Dive into Key State Machines & Internals](#5-deep-dive-into-key-state-machines--internals)
   - [5.1 Two-Stage Request Preparation (`Request` → `PreparedRequest`)](#51-two-stage-request-preparation)
   - [5.2 Incremental HTTP/1.1 Wire Parser (`HttpResponseParser`)](#52-incremental-http11-wire-parser)
   - [5.3 Connection Pooling & Keep-Alive Reuse (`ConnectionPool`)](#53-connection-pooling--keep-alive-reuse)
   - [5.4 Streaming + De-Chunking + RAII Cleanup (`PooledStreamSource`)](#54-streaming--de-chunking--raii-cleanup)
   - [5.5 Redirect Resolution & Credential Stripping (`resolve_redirects`)](#55-redirect-resolution--credential-stripping)
   - [5.6 Digest Authentication Challenge-Response (`HTTPDigestAuth`)](#56-digest-authentication-challenge-response)
   - [5.7 Proxies, `NO_PROXY`, & HTTPS `CONNECT` Tunneling](#57-proxies-no_proxy--https-connect-tunneling)
   - [5.8 Cookie Matching (`CookieJar` / RFC 6265)](#58-cookie-matching-cookiejar--rfc-6265)
6. [Security & Thread-Safety Architecture](#6-security--thread-safety-architecture)
7. [Annotated Codebase Walkthrough (Actual Implementations)](#7-annotated-codebase-walkthrough-actual-implementations)

---

## 1. Design Philosophy & Core Principles

PeregrineJet is built with the same engineering DNA as **Peregrine++**:

1. **Header-Only**: Include `<peregrinejet/peregrinejet.hpp>` and link OpenSSL, Threads, and optional `zlib` (`ws2_32` on Windows). Zero package-manager lock-in.
2. **Sans-I/O Protocol Core**: All HTTP parsing, URL/query encoding, cookie matching, multipart framing, and header validation contain **zero socket or OpenSSL I/O**. Only `connection.hpp` (and `auth.hpp` OpenSSL EVP hashing) touches OS/crypto APIs.
3. **Pluggable Transport (`BaseAdapter`)**: `Session` never calls `socket()` or `SSL_read()` directly. It only calls `BaseAdapter::send(PreparedRequest, RequestOptions)`. Swapping `HTTPAdapter` for `MockAdapter` lets you test redirects, auth, cookies, and hooks in-memory in under 1 millisecond.
4. **RAII Resource Safety**: Sockets, OpenSSL `SSL*`/`SSL_CTX*` handles, and active streaming connections are owned by `std::shared_ptr` / destructors—preventing leaks even when exceptions are thrown or the caller breaks out of `iter_lines()` early.

---

## 2. 5-Layer Sans-I/O Architecture

```text
┌─────────────────────────────────────────────────────────────────────────┐
│ LAYER 5: User API & Session Orchestration                               │
│   • api.hpp       : Stateless get(), post(), put(), patch(), del(), ... │
│   • session.hpp   : Session (defaults, mount(), redirects, trust_env)   │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │ adapter->send(PreparedRequest, RequestOptions)
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ LAYER 4: Transport Adapters & Connection Pooling                        │
│   • adapter.hpp   : BaseAdapter, HTTPAdapter, PooledStreamSource        │
│   • pool.hpp      : Thread-safe ConnectionPool keyed by PoolKey         │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │ borrow() / put() / connect()
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ LAYER 3: Auth & Hooks                                                   │
│   • auth.hpp      : AuthBase, Basic, Proxy, Bearer, Digest (401 retry)  │
│   • hooks.hpp     : HookRegistry (on_response callbacks)                │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │ mutates / inspects
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ LAYER 2: Sans-I/O HTTP Models & Wire Codec                              │
│   • url.hpp       : RFC 3986 parser, IDNA Punycode, resolve_relative()  │
│   • cookies.hpp   : Thread-safe RFC 6265 CookieJar                      │
│   • multipart.hpp : RFC 7578 multipart/form-data encoder                │
│   • request.hpp   : Request, RequestOptions, PreparedRequest            │
│   • response.hpp  : Response, streaming, links(), next(), encoding      │
│   • wire.hpp      : serialize_request(), HttpResponseParser             │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │ built on
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ LAYER 1: Core Primitives & OS/TLS Stream                                │
│   • common.hpp    : Case/trim, URL encode/decode, Base64, CRLF check    │
│   • structures.hpp: CaseInsensitiveMap, codes (HTTP status constants)   │
│   • exceptions.hpp: RequestException hierarchy                          │
│   • json.hpp      : Recursive-descent JSON AST parser & serializer      │
│   • compression.hpp: zlib gzip & deflate decompression                  │
│   • encoding.hpp  : Pure C++ UTF-8 transcoder (Latin-1/1252/UTF-16/32)  │
│   • env.hpp       : Env proxies, NO_PROXY CIDR, CA bundle, .netrc       │
│   • connection.hpp: ByteStream + POSIX/Winsock2 + OpenSSL TcpTlsConn    │
└─────────────────────────────────────────────────────────────────────────┘
```

---

## 3. Complete Module-by-Module Breakdown

| Header | Role & Key Internals |
| :--- | :--- |
| `peregrinejet.hpp` | Master include file. Defines `PEREGRINEJET_VERSION` and `namespace pj = peregrinejet`. |
| `common.hpp` | `detail::to_lower`, `to_upper`, `trim`, `url_encode`/`url_decode`, `form_encode`, `base64_encode`, and `is_valid_header_name`/`is_valid_header_value` (blocks `\r`, `\n`, `\0`, leading spaces). |
| `structures.hpp` | `CaseInsensitiveMap` (stores `(original_key, value)` in a `std::vector` + lowercase index in `std::map` to preserve insertion order and last-set casing) and `codes` enum + `reason_phrase()` + `is_redirect_status()`. |
| `exceptions.hpp` | `RequestException : std::runtime_error` (with `status_code()` and `url()`), plus `HTTPError`, `ConnectionError`, `ProxyError`, `SSLError`, `Timeout`, `ConnectTimeout`, `ReadTimeout`, `TooManyRedirects`, `MissingSchema`, `InvalidSchema`, `InvalidURL`, `InvalidProxyURL`, `InvalidHeader`, `JSONDecodeError`, `ChunkedEncodingError`, `ContentDecodingError`, `StreamConsumedError`, `RetryError`. |
| `json.hpp` | Self-contained C++ recursive-descent JSON parser & serializer supporting `Null`, `Bool`, `Int` (`int64_t`), `Double`, `String` (UTF-8 `\uXXXX` + surrogate pairs), `Array`, `Object`. Throws `JSONDecodeError` with byte offset on malformed input. |
| `url.hpp` | `Url::parse()` (scheme, userinfo, IPv4/IPv6/hostname, port, path, query, fragment), `encode_idna_host()` (RFC 3492 Punycode `xn--...`), `requote_uri()`, `resolve_relative()` (handles `//`, `/abs`, `../rel`), `path_url()`, `defrag_auth()`. |
| `compression.hpp` | `compression::decompress_body()` using `zlib` (`inflateInit2` with `15+16` for `gzip`, `15` / `-15` fallback for `deflate`). |
| `encoding.hpp` | `encoding::to_utf8(data, charset)` pure C++ transcoder for `utf-8`, `utf-8-sig`, `iso-8859-1`/`latin1`, `windows-1252`/`cp1252`, `ascii`, `utf-16`/`le`/`be` (with surrogate pairs), and `utf-32`/`le`/`be`. |
| `env.hpp` | `should_bypass_proxies()` (supports `*`, `.domain.com`, `host:port`, IPv4 CIDR `192.168.1.0/24`), `select_proxy()` (`scheme://host`, `scheme`, `all://host`, `all`), `resolve_proxies()`, `env_ca_bundle()`, `get_netrc_auth()`. |
| `multipart.hpp` | `FormFile` (`from_bytes`, `from_disk`) and `MultipartEncoder` (random 24-hex boundary, RFC 7578 `Content-Disposition` + `Content-Type` headers). |
| `request.hpp` | `RequestOptions` (all per-call settings), `Request` (user inputs), and `PreparedRequest` (wire-ready request). |
| `response.hpp` | `StreamSource` interface + `Response` (`ok()`, `raise_for_status()`, `text()`, `json()`, `iter_content()`, `iter_lines()`, `links()`, `next()`, `encoding_from_headers()`, `guess_json_utf()`). |
| `wire.hpp` | `wire::serialize_request()` and `wire::HttpResponseParser` (incremental state machine). |
| `cookies.hpp` | `Cookie` struct + thread-safe `CookieJar` (`extract_from_response()`, `cookie_header_for()`, RFC 1123/850 `Expires=` parser, `Max-Age=0` deletion). |
| `hooks.hpp` | `HookRegistry` (`on_response()`, `dispatch_response()`, `merge()`). |
| `auth.hpp` | `AuthBase` + `HTTPBasicAuth`, `HTTPProxyAuth`, `BearerAuth`, `HTTPDigestAuth` (OpenSSL EVP `MD5`/`MD5-SESS`/`SHA`/`SHA-256`/`SHA-512` + `401` retry). |
| `connection.hpp` | `ByteStream` interface + `TcpTlsConnection` (POSIX/Winsock2 non-blocking `connect()` + `poll()`/`WSAPoll()`, OpenSSL TLS >= 1.2, SNI, `SSL_set1_host` / IP verification, mTLS, `upgrade_to_tls()`). |
| `pool.hpp` | Thread-safe `ConnectionPool` keyed by `PoolKey` (`scheme`, `host`, `port`, `verify_ssl`, `ca_bundle`, `client_cert`, `client_key`). |
| `adapter.hpp` | `BaseAdapter`, `PooledStreamSource`, and `HTTPAdapter` (retries, HTTP/`CONNECT` & SOCKS4/4a/5/5h proxies, pooling, gzip). |
| `session.hpp` | `Session` (`headers`, `cookies`, `params`, `auth`, `hooks`, `trust_env`, `max_redirects`, `mount()`, `prepare_request()`, `send()`, `resolve_redirects()`). |
| `api.hpp` | Stateless `pj::get()`, `post()`, `put()`, `patch()`, `del()`, `head()`, `options()`, `request()`. |

---

## 4. End-to-End Working Flow (Step-by-Step Trace)

Suppose your application calls:
```cpp
pj::Response res = session.post("https://api.example.com/v1/login", json_body, opts);
```

Here is the exact sequence of events inside PeregrineJet:

1. **Settings & Environment Merge (`Session::request`)**:
   - Constructs a `Request` from `method`, `url`, and `opts`.
   - Merges `Session` defaults (`ca_bundle`, `client_cert`, `client_key`, `verify_ssl`, `stream`) with per-request `opts`.
   - If `trust_env == true`: checks `REQUESTS_CA_BUNDLE` / `CURL_CA_BUNDLE` and resolves proxies via `env::resolve_proxies()` (respecting `NO_PROXY`).
2. **Request Preparation (`Session::prepare_request` → `PreparedRequest`)**:
   - Merges `Session::headers` + `Request::headers` (request wins) and `Session::params` + `Request::params`.
   - Merges `Session::cookies` + `Request::cookies` into a temporary jar to compute the `Cookie:` header for the target URL.
   - Runs `PreparedRequest` steps in order: `prepare_method` → `prepare_url` (IDNA + query + `requote_uri`) → `prepare_headers` (CRLF check) → `prepare_cookies` → `prepare_body` (`Json::dump()` + `Content-Type: application/json` + `Content-Length`) → `prepare_auth` (explicit Basic → `Session::auth` → URL `user:pass@` → `.netrc`).
3. **Adapter Selection (`Session::get_adapter`)**:
   - Scans `adapters_` (sorted by descending prefix length) and picks `"https://"` → `HTTPAdapter`.
4. **Transport Dispatch (`Session::send` → `HTTPAdapter::send`)**:
   - Starts `std::chrono::steady_clock` timer.
   - Checks `env::select_proxy()` for a matching proxy.
   - Builds `PoolKey` and calls `ConnectionPool::borrow(key)`.
   - If no idle live socket is found, calls `TcpTlsConnection::connect()` (or connects to proxy, sends `CONNECT host:port`, and calls `upgrade_to_tls()`).
   - Serializes `PreparedRequest` via `wire::serialize_request()` and writes it to the socket.
   - Reads bytes into `wire::HttpResponseParser` until `is_done()` (or `headers_complete()` if `opts.stream == true`).
   - Records `res.elapsed_ms` right as `adapter->send()` returns.
5. **Auth Retry Hook (`AuthBase::on_response`)**:
   - If `Session::auth` is `HTTPDigestAuth` and the server returned `401 WWW-Authenticate: Digest ...`, `on_response()` parses the challenge, computes `Digest` response hash, resends via `adapter`, and pushes the `401` into `res.history`.
6. **User Hooks & Cookie Extraction**:
   - Runs `HookRegistry::dispatch_response(res)`.
   - Extracts `Set-Cookie` headers from `res.history` and `res` into `Session::cookies`.
7. **Redirect Loop (`Session::resolve_redirects`)**:
   - If `opts.allow_redirects == false` and `res.is_redirect()`: populates `res.next_request` (`res.next()`) and stops.
   - If `opts.allow_redirects == true`: loops while `res.is_redirect()`, draining intermediate bodies, rewriting method/body, stripping `Authorization` on cross-host hops, updating `Cookie:` from `Session::cookies`, and resending (up to `max_redirects = 30`).
8. **Body Finalization**:
   - If `!opts.stream`: body is already loaded and decompressed (`gzip`/`deflate`), and the keep-alive socket is already back in `ConnectionPool`.
   - If `opts.stream`: `res` holds `PooledStreamSource` for lazy `iter_content()` / `iter_lines()`.

---

## 5. Deep Dive into Key State Machines & Internals

### 5.1 Two-Stage Request Preparation
Keeping `Request` separate from `PreparedRequest` ensures:
- You can inspect or sign the exact wire headers/body (`prep.headers`, `prep.body`, `prep.url`) before transmission (`session.prepare_request(req)` → `session.send(prep)`).
- Every header is validated against CRLF injection (`\r`, `\n`, `\0`) before hitting the wire.
- Empty `POST`/`PUT`/`PATCH`/`DELETE` requests always include `Content-Length: 0`.

### 5.2 Incremental HTTP/1.1 Wire Parser
`wire::HttpResponseParser` is a deterministic state machine:
```text
  ParsingHeaders ──("\r\n\r\n")──> determine_body_mode()
                                      ├── HEAD / 1xx / 204 / 304 ──> Done
                                      ├── Transfer-Encoding: chunked ──> ParsingBodyChunkSize
                                      │      <──> ParsingBodyChunkData <──> ParsingBodyChunkCRLF
                                      │      ──("0\r\n")──> ParsingBodyChunkTrailers ──> Done
                                      ├── Content-Length: N ──> ParsingBodyFixed ──> Done
                                      └── (neither) ──> ParsingBodyUntilEOF ──(EOF)──> Done
```
Because it buffers partial lines across `feed()` calls, it works identically whether bytes arrive 1 byte at a time or 64 KB at a time.

### 5.3 Connection Pooling & Keep-Alive Reuse
- `PoolKey` includes `{ scheme, host (or proxy->host), port, verify_ssl, ca_bundle, client_cert, client_key }`. A connection opened with `verify_ssl = false` is **never** reused for a request with `verify_ssl = true`.
- `borrow(key)` pops from the bucket's `std::deque` and calls `conn->is_alive()` (zero-timeout `poll(POLLIN)` + `MSG_PEEK` probe) to evict half-closed/stale sockets automatically.
- `put(key, conn)` only returns a socket to the pool if the body was completely read and the server did not send `Connection: close`.

### 5.4 Streaming + De-Chunking + RAII Cleanup
When `opts.stream = true`:
- `HTTPAdapter` stops reading as soon as `parser.headers_complete()` is true and wraps `(conn, &pool_, key, std::move(parser))` inside `PooledStreamSource`.
- Every `iter_content()` / `iter_lines()` call feeds raw socket bytes through `parser.feed()` and yields `parser.take_decoded_body()`—so chunked framing is stripped transparently.
- On `parser.is_done()`, `PooledStreamSource` immediately returns the socket to `ConnectionPool`. If the caller stops early (`return false;` from callback) or `Response` goes out of scope, `~PooledStreamSource()` closes the socket cleanly.

### 5.5 Redirect Resolution & Credential Stripping
- **Method/Body rules**:
  - `303 See Other` (non-`HEAD`), `302 Found` (non-`HEAD`), and `301 Moved Permanently` (`POST`) → rewrite method to `GET` and drop `body`, `Content-Length`, `Content-Type`, `Transfer-Encoding`.
  - `307 Temporary Redirect` and `308 Permanent Redirect` → preserve original method and body.
- **`should_strip_auth(old_url, new_url)`**: Strips `Authorization` whenever `host` changes, `port` changes (except standard `http:80` → `https:443` upgrade), or `https` downgrades to `http`.

### 5.6 Digest Authentication Challenge-Response
`HTTPDigestAuth` uses OpenSSL `EVP_MD_CTX` (`MD5`, `MD5-SESS`, `SHA`, `SHA-256`, `SHA-512`) and `RAND_bytes()` for `cnonce`. When a `401` arrives with `WWW-Authenticate: Digest ...` (either on the initial request or after a redirect), `on_response()` builds the `Authorization: Digest ...` header, resends the request, and records the `401` in `res.history`.

### 5.7 Proxies, `NO_PROXY`, HTTPS `CONNECT`, & SOCKS4/4a/5/5h Tunneling
1. `env::resolve_proxies()` checks explicit `opts.proxies` and (if `trust_env`) `HTTP_PROXY`, `HTTPS_PROXY`, `ALL_PROXY`, and `NO_PROXY`.
2. `should_bypass_proxies()` checks IPv4 CIDR ranges (e.g. `192.168.1.0/24`) and domain suffixes (e.g. `.internal.local`).
3. For plain `http://` via HTTP proxy: sends `GET http://target/path HTTP/1.1` with `Proxy-Authorization`.
4. For `https://` via HTTP proxy: opens TCP to proxy, sends `CONNECT target:port HTTP/1.1`, verifies `200`, and calls `TcpTlsConnection::upgrade_to_tls()` so end-to-end TLS runs inside the tunnel.
5. For `socks4://`, `socks4a://`, `socks5://`, `socks5h://` (default port `1080`):
   - `establish_socks4_tunnel()`: sends `VN=4, CD=1` with IPv4 (or `0.0.0.1` + domain for `socks4a`), optional user ID, and verifies `0x5A` granted.
   - `establish_socks5_tunnel()`: negotiates No-Auth (`0x00`) or RFC 1929 Username/Password (`0x02`), sends `CMD=CONNECT` with `ATYP` IPv4 (`0x01`), IPv6 (`0x04`), or Domain (`0x03` for `socks5h`), and drains `BND.ADDR`/`BND.PORT`.
   - Always sends relative `path_url` (`use_proxy_full_url = false`) over the tunnel, and calls `upgrade_to_tls()` when target scheme is `https://`.

### 5.8 Cookie Matching (`CookieJar` / RFC 6265)
- `Set-Cookie` without `Domain=` creates a **host-only** cookie (`host_only = true`); with `Domain=` it allows subdomain matching (after verifying the domain matches the origin host).
- `Secure` cookies are never sent over plain `http://`.
- Outgoing `Cookie:` header sorts matched cookies by **longest `Path` first**.
- Supports both `Max-Age=` (including `Max-Age=0` deletion) and `Expires=` HTTP-dates.

### 5.9 Automatic Non-UTF-8 Transcoding (`encoding.hpp`)
- `Response::body` retains the raw (decompressed) byte sequence exactly as sent by the server.
- `Response::text()` calls `encoding::to_utf8(body, encoding)` when `encoding` is non-UTF-8, caching the UTF-8 result in `decoded_text_`.
- `Response::json()` uses `encoding` if present, or `Response::guess_json_utf(body)` (RFC 4627 BOM/null-pattern detection for UTF-16/UTF-32) before parsing UTF-8 JSON.

---

## 6. Security & Thread-Safety Architecture

- **CRLF / Header Injection Defense**: `PreparedRequest::prepare_headers()` rejects any header name/value containing `\r`, `\n`, `\0`, or invalid leading whitespace (`InvalidHeader`).
- **Strict TLS Verification by Default**: `verify_ssl = true`, minimum `TLS 1.2`, SNI (`SSL_set_tlsext_host_name`), and hostname/IP SAN verification (`SSL_set1_host` / `X509_VERIFY_PARAM_set1_ip_asc`).
- **Cross-Host Credential Protection**: `should_strip_auth()` prevents leaking `Authorization` headers across domains or `https` → `http` downgrades.
- **Mutex-Protected Shared State**: `ConnectionPool` and `CookieJar` and `HTTPDigestAuth` all guard internal state with `std::mutex`.

---

## 7. Annotated Codebase Walkthrough (Actual Implementations)

Below are the core implementations from `include/peregrinejet/` with line-by-line explanations of *why* each piece is written the way it is.

### 7.1 `CaseInsensitiveMap` (`include/peregrinejet/structures.hpp`)

HTTP header names are case-insensitive (`Content-Type` == `content-type`), but preserving the caller's original casing and insertion order makes debugging and wire output clean:

```cpp
class CaseInsensitiveMap {
    std::vector<std::pair<std::string, std::string>> entries_; // preserves order + original case
    std::map<std::string, size_t> index_;                      // lowercase key -> index in entries_
public:
    void set(const std::string& key, const std::string& value) {
        std::string lower = detail::to_lower(key);
        auto it = index_.find(lower);
        if (it != index_.end()) {
            entries_[it->second] = Entry(key, value); // updates casing to last-set key
        } else {
            index_[lower] = entries_.size();
            entries_.push_back(Entry(key, value));
        }
    }
};
```

### 7.2 `PreparedRequest::prepare()` (`include/peregrinejet/request.hpp`)

This enforces the exact 7-step preparation order so `prepare_auth()` sees the final URL, `Content-Type`, and `Content-Length`:

```cpp
void prepare(...) {
    prepare_method(raw_method);      // 1. Uppercase verb ("get" -> "GET")
    prepare_url(raw_url, params);    // 2. Parse URL, IDNA Punycode, append ?params, requote_uri
    prepare_headers(raw_headers);    // 3. Validate CRLF injection & populate CaseInsensitiveMap
    prepare_cookies(cookie_header);  // 4. Attach Cookie header (if not already set)
    prepare_body(raw_data, form, json_payload, has_json, files); // 5. Encode body & Content-Length
    prepare_auth(basic_user, basic_pass, has_basic_auth);        // 6. Apply Auth & recompute Length
}

void prepare_content_length() {
    if (!body.empty()) {
        headers.set("Content-Length", std::to_string(body.size()));
    } else if (method != "GET" && method != "HEAD" && !headers.contains("Content-Length")) {
        headers.set("Content-Length", "0"); // Required by HTTP/1.1 servers on empty POST/PUT
    }
}
```

### 7.3 Incremental HTTP/1.1 Wire Parser (`include/peregrinejet/wire.hpp`)

`HttpResponseParser::feed(data, len)` appends incoming socket bytes to `buffer_` and loops until it either needs more bytes or reaches `Done`:

```cpp
void advance() {
    while (state_ != Done) {
        if (state_ == ParsingHeaders) {
            size_t hdr_end = buffer_.find("\r\n\r\n");
            if (hdr_end == std::string::npos) return; // Wait for more bytes
            parse_head(buffer_.substr(0, hdr_end));
            buffer_.erase(0, hdr_end + 4);
            determine_body_mode(); // HEAD/1xx/204/304 -> Done; chunked -> ChunkSize; CL -> Fixed
            continue;
        }
        if (state_ == ParsingBodyFixed) {
            size_t take = std::min(content_length_ - body_bytes_read_, buffer_.size());
            if (take == 0) return;
            body_.append(buffer_, 0, take);
            buffer_.erase(0, take);
            body_bytes_read_ += take;
            if (body_bytes_read_ >= content_length_) state_ = Done;
            continue;
        }
        if (state_ == ParsingBodyChunkSize) {
            size_t line_end = buffer_.find("\r\n");
            if (line_end == std::string::npos) return;
            std::string line = buffer_.substr(0, line_end);
            buffer_.erase(0, line_end + 2);
            // Strip ";ext", parse hex size; 0 -> ParsingBodyChunkTrailers, >0 -> ParsingBodyChunkData
            ...
        }
    }
}
```

### 7.4 `ConnectionPool` & Stale Socket Eviction (`include/peregrinejet/pool.hpp`)

Before returning a pooled socket to a caller, `borrow()` checks `is_alive()` (a non-blocking `poll()` + `MSG_PEEK` probe) so a connection closed by the server while idle is discarded instead of failing mid-request:

```cpp
std::shared_ptr<ByteStream> borrow(const PoolKey& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = pools_.find(key);
    if (it == pools_.end()) return nullptr;

    auto& q = it->second;
    while (!q.empty()) {
        auto conn = q.back();
        q.pop_back();
        if (conn && conn->is_alive()) return conn; // Healthy keep-alive socket
        if (conn) conn->close();                   // Stale socket: close and try next
    }
    return nullptr;
}
```

### 7.5 Non-Blocking Connect Timeout, TLS, & `CONNECT` Upgrade (`include/peregrinejet/connection.hpp`)

1. **Connect Timeout**: Socket is set `O_NONBLOCK` (`ioctlsocket(FIONBIO)` on Windows), `::connect()` starts the TCP handshake, and `poll_socket(fd, POLLOUT, connect_timeout_ms)` enforces the exact connect deadline (throwing `ConnectTimeout` on `0`).
2. **TLS & SNI**:
```cpp
SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
SSL_set_tlsext_host_name(ssl, host.c_str()); // SNI for virtual hosting / CDNs
// Hostname or IP SAN verification:
if (is_ip_literal) X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl), host.c_str());
else SSL_set1_host(ssl, host.c_str());
```
3. **HTTPS Proxy Tunnel (`adapter.hpp`)**: Connects plain TCP to the proxy, sends `CONNECT target:port HTTP/1.1`, reads `200 Connection Established`, and calls `tcp->upgrade_to_tls(...)` on the exact same socket descriptor.

### 7.6 `PooledStreamSource` (`include/peregrinejet/adapter.hpp`)

When `opts.stream == true`, `HTTPAdapter::send_once()` returns as soon as headers are parsed and hands ownership of `(conn, &pool_, key, parser)` to `PooledStreamSource`:

```cpp
size_t read_chunk(char* buf, size_t max_len) override {
    while (pending_.empty()) {
        if (parser_.is_done() || !conn_) { release_connection(); return 0; }
        char tmp[8192];
        size_t n = conn_->read(tmp, sizeof(tmp), read_timeout_ms_);
        if (n == 0) { parser_.finish_eof(); pending_ = parser_.take_decoded_body(); break; }
        parser_.feed(tmp, n);                      // De-chunks incrementally!
        pending_ = parser_.take_decoded_body();
        if (parser_.is_done()) release_connection(); // Returns keep-alive socket to pool!
    }
    size_t take = std::min(max_len, pending_.size());
    std::memcpy(buf, pending_.data(), take);
    pending_.erase(0, take);
    return take;
}
```

### 7.7 `Session::send()` & `resolve_redirects()` (`include/peregrinejet/session.hpp`)

Notice the exact order in `Session::send()`:
```cpp
auto start = std::chrono::steady_clock::now();
Response res = adapter->send(prep, opts);
res.elapsed_ms = std::chrono::duration<double, std::milli>(
    std::chrono::steady_clock::now() - start).count();

if (auth) {
    auth->on_response(res, [&](PreparedRequest& retry_req) {
        return get_adapter(retry_req.url)->send(retry_req, opts);
    });
}
hooks.dispatch_response(res);

for (const auto& h : res.history) {
    cookies.extract_from_response(h.request.parsed_url, h.raw_set_cookies);
}
cookies.extract_from_response(res.request.parsed_url, res.raw_set_cookies);

if (opts.allow_redirects) {
    res = resolve_redirects(std::move(res), opts);
} else if (res.is_redirect()) {
    res.next_request = std::make_shared<PreparedRequest>(build_redirect_request(res));
}
if (!opts.stream) res.text(); // Loads & decompresses body if streamed internally
```

And inside `build_redirect_request()` + `should_strip_auth()`:
```cpp
// Strip Authorization if host changed, port changed (excluding http:80 -> https:443), or https -> http
static bool should_strip_auth(const Url& old_url, const Url& new_url) {
    if (old_url.host != new_url.host) return true;
    if (old_url.scheme == "http" && (old_url.port == 0 || old_url.port == 80) &&
        new_url.scheme == "https" && (new_url.port == 0 || new_url.port == 443)) {
        return false;
    }
    return old_url.scheme != new_url.scheme || old_url.effective_port() != new_url.effective_port();
}
```

### 7.8 Socket-Free Testing with `MockAdapter` (`tests/mock_adapter.hpp`)

Because `Session` only depends on `BaseAdapter`, you can test complex flows (redirects, cookies, Digest auth) in-memory without opening a single socket:

```cpp
auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
    [](const pj::PreparedRequest& req, const pj::RequestOptions&) -> pj::Response {
        pj::Response r;
        r.status_code = 200;
        r.body = "{\"echo\":\"" + req.url + "\"}";
        r.content_consumed = true;
        return r;
    });

pj::Session s;
s.mount("https://", mock);
pj::Response res = s.get("https://test.local/hello");
```
