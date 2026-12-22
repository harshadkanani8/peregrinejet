# PeregrineJet User Guide (Beginner to Advanced)

This guide covers every feature of **PeregrineJet**—from a 5-line `GET` request to connection pooling, proxies, mTLS, streaming, custom adapters, and production best practices.

---

## Table of Contents

1. [Installation & CMake Integration](#1-installation--cmake-integration)
2. [Beginner: Stateless Requests (`pj::get`, `pj::post`, ...)](#2-beginner-stateless-requests)
3. [Working with JSON (`pj::Json`)](#3-working-with-json-pjjson)
4. [Timeouts & Error Handling](#4-timeouts--error-handling)
5. [Intermediate: `pj::Session` & Connection Pooling](#5-intermediate-pjsession--connection-pooling)
6. [Cookies (`CookieJar`)](#6-cookies-cookiejar)
7. [Authentication (`Basic`, `Bearer`, `Digest`, `.netrc`)](#7-authentication-basic-bearer-digest-netrc)
8. [Redirects, `history`, `next()`, & `links()`](#8-redirects-history-next--links)
9. [Advanced: Streaming (`iter_content`, `iter_lines`)](#9-advanced-streaming-iter_content-iter_lines)
10. [Multipart File Uploads (`FormFile`)](#10-multipart-file-uploads-formfile)
11. [Proxies (`HTTP_PROXY`, `NO_PROXY`, `CONNECT`) & TLS / mTLS](#11-proxies--tls--mtls)
12. [Hooks, Custom `BaseAdapter`, & `MockAdapter` Testing](#12-hooks-custom-baseadapter--mockadapter-testing)
13. [Best Practices Checklist](#13-best-practices-checklist)

---

## 1. Installation & CMake Integration

PeregrineJet is **header-only C++** with OpenSSL, Threads, and optional `zlib` (for automatic `gzip`/`deflate` decompression).

```cmake
add_subdirectory(peregrinejet)
target_link_libraries(my_app PRIVATE peregrinejet::peregrinejet) # or peregrine::jet
```

Or compile directly on Linux/macOS:
```bash
g++ -std=c++11 -I include main.cpp -lssl -lcrypto -lz -lpthread -DPEREGRINEJET_HAS_ZLIB=1 -o my_app
```

---

## 2. Beginner: Stateless Requests

```cpp
#include <iostream>
#include "peregrinejet/peregrinejet.hpp"

int main() {
    pj::RequestOptions opts;
    opts.params = {{"q", "cpp11"}, {"page", "1"}};
    opts.headers.set("Accept", "application/json");
    opts.timeout_ms = 5000;

    pj::Response res = pj::get("https://httpbin.org/get", opts);
    res.raise_for_status();

    std::cout << "Status: " << res.status_code << "\n";
    std::cout << "Elapsed: " << res.elapsed_ms << " ms\n";
    std::cout << res.text() << "\n";
}
```

Available stateless functions: `pj::get`, `pj::post`, `pj::put`, `pj::patch`, `pj::del` (DELETE), `pj::head` (defaults `allow_redirects = false`), `pj::options`, and `pj::request`.

> **Note**: Each stateless call creates a temporary `Session` and closes its connection pool on return. Use `pj::Session` whenever you make multiple requests.

---

## 3. Working with JSON (`pj::Json`)

```cpp
pj::Json payload = pj::Json::object();
payload["user"] = "harshad";
payload["roles"] = pj::Json::array();
payload["roles"].push_back("admin");

pj::Response res = pj::post("https://httpbin.org/post", payload);
res.raise_for_status();

pj::Json parsed = res.json();
std::cout << parsed["json"]["user"].as_string() << "\n";
```

- `pj::post(url, json_payload)` automatically serializes `Json::dump()` and sets `Content-Type: application/json`.
- Invalid JSON in `res.json()` throws `pj::JSONDecodeError` (with `.pos()` byte offset).

---

## 4. Timeouts & Error Handling

You can set a single timeout (`opts.timeout_ms`) or separate connect and read timeouts:

```cpp
pj::RequestOptions opts;
opts.connect_timeout_ms = 3000; // TCP + TLS handshake limit
opts.read_timeout_ms = 10000;   // Socket read limit

try {
    pj::Response res = pj::get("https://api.example.com/slow", opts);
    res.raise_for_status();
} catch (const pj::ConnectTimeout& e) {
    // Safe to retry
} catch (const pj::ReadTimeout& e) {
    // Server took too long to send data
} catch (const pj::SSLError& e) {
    // TLS handshake or certificate verification failed
} catch (const pj::HTTPError& e) {
    // 4xx or 5xx status code (e.status_code() has the HTTP code)
} catch (const pj::RequestException& e) {
    // Base class for all PeregrineJet errors
}
```

---

## 5. Intermediate: `pj::Session` & Connection Pooling

`pj::Session` persists headers, cookies, auth, TLS settings, and a `ConnectionPool` across requests:

```cpp
pj::Session s;
s.headers.set("User-Agent", "MyService/2.0");
s.params = {{"api_version", "2"}};

// Reuses the same TCP+TLS connection via HTTP/1.1 keep-alive
auto r1 = s.get("https://api.example.com/users");
auto r2 = s.get("https://api.example.com/projects");
```

To customize pool size or automatic retries on connection failures:
```cpp
auto adapter = std::make_shared<pj::HTTPAdapter>(/*pool_connections=*/16, /*pool_maxsize=*/32, /*max_retries=*/3);
s.mount("https://", adapter);
s.mount("http://", adapter);
```

---

## 6. Cookies (`CookieJar`)

`Session::cookies` automatically extracts `Set-Cookie` headers (respecting `Domain`, `Path`, `Secure`, `HttpOnly`, `Max-Age`, and `Expires=` HTTP-dates) and sends matching `Cookie:` headers on subsequent requests.

```cpp
pj::Session s;
s.cookies.set("theme", "dark", "example.com", "/");
std::string val = s.cookies.get("theme");
bool exists = s.cookies.contains("theme");
s.cookies.remove("theme", "example.com", "/");
```

---

## 7. Authentication (`Basic`, `Bearer`, `Digest`, `.netrc`)

```cpp
pj::Session s;

// Option A: Basic Auth
s.auth = std::make_shared<pj::HTTPBasicAuth>("alice", "secret");

// Option B: Bearer / JWT Token
s.auth = std::make_shared<pj::BearerAuth>("eyJhbGci...");

// Option C: HTTP Digest Auth (automatically handles 401 WWW-Authenticate challenges)
s.auth = std::make_shared<pj::HTTPDigestAuth>("alice", "secret");
```

If `s.trust_env` is `true` (default) and no auth is provided, PeregrineJet also checks `~/.netrc` (or `$NETRC`) for matching `machine <host> login ... password ...` entries.

---

## 8. Redirects, `history`, `next()`, & `links()`

By default, `Session` follows up to `max_redirects = 30` (`301`, `302`, `303`, `307`, `308`), recording intermediate responses in `res.history`, stripping `Authorization` on cross-host or `https`→`http` redirects, and throwing `pj::TooManyRedirects` if the limit is exceeded.

```cpp
// Inspect redirect without following it:
pj::RequestOptions opts;
opts.allow_redirects = false;
pj::Response r = s.get("https://example.com/old", opts);
if (r.is_redirect() && r.next()) {
    std::cout << "Would redirect to: " << r.next()->url << "\n";
}

// Parse RFC 8288 Link pagination headers:
auto link_map = r.links();
if (link_map.count("next")) {
    std::string next_page = link_map["next"]["url"];
}
```

---

## 9. Advanced: Streaming (`iter_content`, `iter_lines`)

Set `opts.stream = true` to avoid buffering large payloads in memory. `PooledStreamSource` incrementally de-chunks `Transfer-Encoding: chunked` responses and returns keep-alive sockets to the pool on EOF (or closes them via RAII if you break early).

```cpp
pj::RequestOptions opts;
opts.stream = true;

pj::Response r = s.get("https://httpbin.org/stream/100", opts);
r.raise_for_status();

r.iter_lines([](const std::string& line) -> bool {
    std::cout << line << "\n";
    return true; // return false to stop early
});
```

---

## 10. Multipart File Uploads (`FormFile`)

```cpp
pj::RequestOptions opts;
opts.form = {{"title", "Firmware v2.1"}};
opts.files.push_back(pj::FormFile::from_disk("firmware", "/path/to/fw.bin", "application/octet-stream"));
// Or from memory:
// opts.files.push_back(pj::FormFile::from_bytes("note", "readme.txt", "hello", "text/plain"));

pj::Response res = s.post("https://api.example.com/upload", opts);
```

---

## 11. Proxies & TLS / mTLS

### Proxies (HTTP, HTTPS `CONNECT`, and SOCKS4/4a/5/5h)
- **Environment variables** (when `s.trust_env == true`): `HTTP_PROXY`, `HTTPS_PROXY`, `ALL_PROXY`, `NO_PROXY` (supports `.domain.com` suffixes, `host:port`, and IPv4 CIDR `192.168.1.0/24`).
- **Explicit HTTP/HTTPS proxies**:
```cpp
pj::RequestOptions opts;
opts.proxies["https"] = "http://user:pass@proxy.local:8080";
opts.proxies["no_proxy"] = "localhost,127.0.0.1,10.0.0.0/8";
```
HTTPS requests through an HTTP proxy automatically establish a `CONNECT host:port` tunnel before starting the OpenSSL TLS handshake.

- **SOCKS4 / SOCKS4a / SOCKS5 / SOCKS5h proxies** (default port `1080`):
```cpp
pj::RequestOptions opts;
// socks5h:// resolves DNS remotely on the SOCKS5 proxy and supports RFC 1929 auth:
opts.proxies["http"]  = "socks5h://alice:secret@127.0.0.1:1080";
opts.proxies["https"] = "socks5h://alice:secret@127.0.0.1:1080";

// socks4a:// also forwards hostnames to the proxy (0.0.0.1); socks4:// / socks5:// resolve locally:
// opts.proxies["all"] = "socks4a://userid@127.0.0.1:1080";
```
Unlike HTTP proxies, SOCKS tunnels forward raw TCP streams: plain `http://` requests send relative request paths (`GET /path HTTP/1.1`), and `https://` requests call `upgrade_to_tls()` after the SOCKS handshake completes. Auth or tunnel failures throw `pj::ProxyError`.

### Character Encoding & Automatic UTF-8 Transcoding
`Response::body` always preserves the raw (decompressed) bytes from the server. When `Response::encoding` is set from `Content-Type` (e.g. `ISO-8859-1`, `Windows-1252`, `UTF-16LE`, `UTF-16BE`, `UTF-32LE`, `UTF-32BE`, `UTF-8-SIG`), `Response::text()` automatically transcodes to UTF-8 via `peregrinejet::encoding::to_utf8()` without external `iconv`/`icu` dependencies. You can also override `res.encoding = "windows-1252"` before calling `res.text()`. `Response::json()` uses `res.encoding`, or falls back to `Response::guess_json_utf(res.body)` when `res.encoding` is empty.

### Custom CA Bundle & Mutual TLS (mTLS)
```cpp
pj::Session s;
s.ca_bundle = "/etc/ssl/certs/custom-ca.pem"; // or REQUESTS_CA_BUNDLE env var
s.client_cert = "/path/to/client.crt";
s.client_key = "/path/to/client.key";
```

---

## 12. Advanced Usage: `PreparedRequest`, Custom `AuthBase`, Custom Verbs & `MockAdapter`

### Inspecting or Signing a `PreparedRequest` Before Sending
```cpp
pj::Session s;
pj::Request req;
req.method = "POST";
req.url = "https://api.example.com/signed";
req.data = "payload";

pj::PreparedRequest prep = s.prepare_request(req);
prep.headers.set("X-Signature", "hmac-sha256-hex");
pj::Response res = s.send(prep);
```

### Custom Authentication (`AuthBase`)
```cpp
class ApiKeyAuth : public pj::AuthBase {
public:
    explicit ApiKeyAuth(std::string key) : key_(std::move(key)) {}
    void apply(pj::PreparedRequest& req) override {
        req.headers.set("X-API-Key", key_);
    }
private:
    std::string key_;
};
```

### Custom HTTP Verbs
```cpp
pj::Response r = pj::request("MKCOL", "https://webdav.example.com/folder");
```

### Response Hooks
```cpp
s.hooks.on_response([](pj::Response& r) {
    std::cout << r.request.method << " " << r.url << " -> " << r.status_code << "\n";
});
```

### Socket-Free Unit Testing with `BaseAdapter`
Implement `pj::BaseAdapter` and mount it on `Session` (`s.mount("https://", mock)`) to test your client logic in-memory without touching the network (see `tests/mock_adapter.hpp`).

---

## 13. Best Practices Checklist

1. **Always set `timeout_ms`** (or `connect_timeout_ms` + `read_timeout_ms`) in production.
2. **Reuse a `pj::Session`** per thread/worker to benefit from TCP/TLS keep-alive pooling.
3. **Call `res.raise_for_status()`** or check `res.ok()` before parsing `res.json()`.
4. **Use `stream = true`** for large downloads or SSE/NDJSON feeds.
5. **Keep `verify_ssl = true`** in production; use `ca_bundle` for internal CAs instead of disabling verification.
