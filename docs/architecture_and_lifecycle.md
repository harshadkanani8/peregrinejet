# PeregrineJet Architecture & Request Lifecycle (In-Depth Guide)

This document traces the complete **software architecture** and **end-to-end execution flow** of **PeregrineJet**—from the moment user code calls `pj::get(...)` or `session.request(...)` to the moment a `Response` is parsed, decompressed, redirected, or streamed and its underlying socket is returned to the `ConnectionPool`.

---

## 1. High-Level 5-Layer Architecture (Sans-I/O Separation)

PeregrineJet is designed with strict **Sans-I/O separation**: all HTTP protocol logic (URL parsing, header validation, cookie matching, multipart encoding, wire serialization, and chunked response parsing) is completely decoupled from POSIX/Winsock2 sockets and OpenSSL TLS.

```text
  ┌─────────────────────────────────────────────────────────────────────┐
  │ Layer 5: Top-Level API & Session                                    │
  │   api.hpp (get, post, put, patch, del, head, options, request)      │
  │   session.hpp (Session: defaults, cookies, redirects, mount())      │
  └──────────────────────────────────┬──────────────────────────────────┘
                                     │ calls adapter->send(PreparedRequest, RequestOptions)
                                     ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │ Layer 4: Transport Adapters & Connection Pooling                    │
  │   adapter.hpp (BaseAdapter, HTTPAdapter, PooledStreamSource)        │
  │   pool.hpp (ConnectionPool keyed by PoolKey)                        │
  └──────────────────────────────────┬──────────────────────────────────┘
                                     │ borrows / dials ByteStream
                                     ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │ Layer 3: Authentication & Hooks                                     │
  │   auth.hpp (AuthBase, HTTPBasicAuth, HTTPProxyAuth, BearerAuth,     │
  │             HTTPDigestAuth)                                         │
  │   hooks.hpp (HookRegistry: on_response callbacks)                   │
  └──────────────────────────────────┬──────────────────────────────────┘
                                     │ operates on
                                     ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │ Layer 2: Sans-I/O HTTP Models & Wire Codec                          │
  │   url.hpp, cookies.hpp, multipart.hpp, request.hpp,                 │
  │   response.hpp, wire.hpp (serialize_request, HttpResponseParser)    │
  └──────────────────────────────────┬──────────────────────────────────┘
                                     │ uses
                                     ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │ Layer 1: Core Primitives & Cross-Platform Stream                    │
  │   common.hpp, structures.hpp (CaseInsensitiveMap, codes),           │
  │   exceptions.hpp, json.hpp, compression.hpp, env.hpp,               │
  │   connection.hpp (ByteStream, TcpTlsConnection)                     │
  └─────────────────────────────────────────────────────────────────────┘
```

### Why `BaseAdapter` Matters
`Session` never touches sockets or OpenSSL directly—it only talks to `std::shared_ptr<BaseAdapter>`. This enables:
1. **`HTTPAdapter`**: Production TCP/TLS + `ConnectionPool` + proxy `CONNECT` + retries.
2. **`MockAdapter`** (`tests/mock_adapter.hpp`): In-memory, socket-free unit testing of redirects, cookies, auth, and hooks in sub-millisecond time.
3. **Custom Adapters**: Rate-limiting, caching, or custom IPC transports mounted per URL prefix via `session.mount(prefix, adapter)`.

---

## 2. Two-Stage Request Model: `Request` vs. `PreparedRequest`

Separates user intent from wire-ready bytes:

- **`Request`**: Holds raw, unvalidated user inputs (`method`, `url`, `params`, `headers`, `cookies`, `data`, `form`, `json`, `files`, `auth`).
- **`PreparedRequest`**: Wire-ready immutable-in-flight object produced by `PreparedRequest::prepare()` in a **strict 7-step order**:

```text
  1. prepare_method()   ──> Uppercase HTTP verb ("get" -> "GET"), reject empty
  2. prepare_url()      ──> Parse RFC 3986 URL, IDNA Punycode encode non-ASCII host,
                            append QueryParams, requote_uri()
  3. prepare_headers()  ──> Validate every header name/value against CRLF injection,
                            store in CaseInsensitiveMap
  4. prepare_cookies()  ──> Query CookieJar::cookie_header_for(parsed_url), set Cookie
  5. prepare_body()     ──> Priority: files (multipart/form-data)
                                   -> json (application/json)
                                   -> form (application/x-www-form-urlencoded)
                                   -> raw data
                            Compute Content-Length (sets "0" for empty non-GET/HEAD)
  6. prepare_auth()     ──> Explicit Basic / AuthBase / URL user:pass@ / .netrc
                            Recompute Content-Length if auth modified body
  7. prepare_hooks()    ──> Merge Session + Request HookRegistry
```

> **Why `prepare_auth()` runs after `prepare_body()`**: Schemes like `HTTPDigestAuth` or HMAC request-signing require the final `path_url()`, `Content-Type`, and `Content-Length` to already be computed before signing.

---

## 3. End-to-End Request Lifecycle (10-Step Pipeline)

```text
User Code: pj::get(url, opts) / session.request(method, url, opts)
  │
  ▼
[Step 1] Session Scope
  │  Stateless api.hpp creates a temporary Session (closed on return).
  │  Persistent Session reuses headers, cookies, auth, adapters, and ConnectionPool.
  ▼
[Step 2] Merge Settings & Environment (trust_env)
  │  • Merge Session::headers + RequestOptions::headers (request wins)
  │  • Merge Session::params + RequestOptions::params
  │  • Merge Session::cookies + RequestOptions::cookies
  │  • If trust_env: resolve HTTP_PROXY/HTTPS_PROXY/NO_PROXY, REQUESTS_CA_BUNDLE, .netrc
  ▼
[Step 3] Prepare Request (PreparedRequest)
  │  Runs the 7-step preparation sequence above.
  ▼
[Step 4] Adapter Selection (Session::get_adapter)
  │  Matches longest registered lowercase prefix in Session::adapters_
  │  (default: "https://" and "http://"; throws InvalidSchema if unmatched).
  ▼
[Step 5] Transport & Connection Acquisition (HTTPAdapter::send)
  │  • Build PoolKey { scheme, host/proxy, port, verify_ssl, ca_bundle, client_cert, client_key }
  │  • Borrow idle ByteStream from ConnectionPool (checks is_alive(), evicts dead sockets)
  │  • If none: TcpTlsConnection::connect() (non-blocking connect + poll() timeout)
  │    - If HTTP proxy + HTTPS: send CONNECT host:port -> expect 200 -> upgrade_to_tls()
  │    - If SOCKS4/4a/5/5h proxy: SOCKS handshake (+ RFC 1929 auth if set) -> upgrade_to_tls() if HTTPS
  │    - If HTTPS direct: OpenSSL TLS_client_method(), TLS >= 1.2, SNI, hostname/IP verify
  ▼
[Step 6] Wire Transmission & Response Head Parsing
  │  • serialize_request(prep, use_proxy_full_url) -> conn->write_all()
  │  • Feed socket bytes into wire::HttpResponseParser until headers complete
  │  • Determine framing: no-body (HEAD/1xx/204/304), chunked, Content-Length, or EOF
  │  • Measure Response::elapsed_ms around adapter->send()
  ▼
[Step 7] Auth Challenge Hook (e.g. HTTPDigestAuth)
  │  • If AuthBase::on_response() intercepts 401 WWW-Authenticate: Digest,
  │    builds Digest header, resends via adapter, and pushes 401 into res.history.
  ▼
[Step 8] User Response Hooks & Cookie Extraction
  │  • HookRegistry::dispatch_response(res)
  │  • CookieJar::extract_from_response() for res.history and res
  ▼
[Step 9] Redirect Resolution (Session::resolve_redirects)
  │  • If !allow_redirects && is_redirect(): populate res.next_request and stop.
  │  • While is_redirect() and hops < max_redirects (default 30):
  │    - Drain & close intermediate response body so socket is released
  │    - Resolve relative/protocol-relative Location against current URL
  │    - Rewrite method (303 non-HEAD -> GET; 302 non-HEAD -> GET; 301 POST -> GET)
  │    - Purge body/Content-Length/Content-Type unless 307 or 308
  │    - Strip Authorization if host/port changed or https->http downgraded
  │    - Re-apply CookieJar header for new URL, resend, run auth/hooks/cookies
  ▼
[Step 10] Body Consumption, Decompression & Connection Return
  │  • If !stream: body is read, decompressed (gzip/deflate via zlib), and keep-alive
  │    socket is returned to ConnectionPool (unless Connection: close).
  │  • If stream: Response holds PooledStreamSource (incremental de-chunking + RAII
  │    pool return on EOF or close on early destruction).
```

---

## 4. Sequence Diagram

```text
Caller          Session         HTTPAdapter      ConnectionPool    TcpTlsConnection
  │                │                 │                 │                  │
  │── get(url) ───>│                 │                 │                  │
  │                │── prepare()     │                 │                  │
  │                │── send(prep) ──>│                 │                  │
  │                │                 │── borrow(key) ─>│                  │
  │                │                 │<─ null / conn ──│                  │
  │                │                 │── connect() (if null) ────────────>│
  │                │                 │── write_all(raw_req) ─────────────>│
  │                │                 │<─ read() -> HttpResponseParser ────│
  │                │                 │── put(key, conn) ────────────────>│
  │                │<─ Response ─────│                 │                  │
  │                │── auth/hooks    │                 │                  │
  │                │── cookies       │                 │                  │
  │                │── redirects?    │                 │                  │
  │<─ Response ────│                 │                 │                  │
```

---

## 5. Thread Safety & Resource Ownership

| Component | Thread Safety | Ownership / Lifecycle |
| :--- | :--- | :--- |
| **`Session`** | Not intended for concurrent mutation without external sync; `CookieJar` and `ConnectionPool` inside are mutex-protected. | User-owned; `~Session()` closes all mounted adapters. |
| **`ConnectionPool`** | Fully thread-safe (`std::mutex` guards bucket map and borrow/put/clear). | Owned by `HTTPAdapter`. |
| **`CookieJar`** | Fully thread-safe (`mutable std::mutex` guards all reads, writes, and `Set-Cookie` extraction). | Embedded in `Session`. |
| **`HTTPDigestAuth`** | Fully thread-safe (`std::mutex` guards `nonce_count_`, `last_nonce_`, and `chal_`). | Shared via `std::shared_ptr<AuthBase>`. |
| **`PreparedRequest` / `Response`** | Value types (stack/move-allocated per call). | Caller-owned; streaming `Response` holds `std::shared_ptr<StreamSource>` (RAII socket cleanup). |
