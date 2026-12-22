# PeregrineJet API Reference

Master header: `#include "peregrinejet/peregrinejet.hpp"`  
Namespaces: `peregrinejet` (short alias `pj`).

---

## 1. Main Interface (`api.hpp`)

All of PeregrineJet's stateless functionality can be accessed via these functions. Each creates a scoped `Session`, sends the request, and returns `pj::Response`.

### `pj::request(method, url, opts = RequestOptions())` → `Response`
- **Parameters**:
  - `method` (`const std::string&`): HTTP method (`GET`, `OPTIONS`, `HEAD`, `POST`, `PUT`, `PATCH`, `DELETE`, or custom verb).
  - `url` (`const std::string&`): Target URL.
  - `opts` (`const RequestOptions&`): Optional `params`, `headers`, `cookies`, `data`, `form`, `json`, `files`, `auth_*`, `timeout_ms`, `connect_timeout_ms`, `read_timeout_ms`, `allow_redirects`, `stream`, `verify_ssl`, `ca_bundle`, `client_cert`, `client_key`, `proxies`.
- **Returns**: `pj::Response`
- **Raises**: `RequestException` subclasses on network, TLS, timeout, redirect, or URL errors.

### Verb Helpers
- `pj::get(url, opts = {})` → `Response` (`allow_redirects = true`)
- `pj::head(url, opts = {})` → `Response` (defaults `allow_redirects = false`)
- `pj::options(url, opts = {})` → `Response`
- `pj::post(url, opts = {})` / `pj::post(url, Json, opts = {})` → `Response`
- `pj::put(url, opts = {})` / `pj::put(url, Json, opts = {})` → `Response`
- `pj::patch(url, opts = {})` / `pj::patch(url, Json, opts = {})` → `Response`
- `pj::del(url, opts = {})` → `Response`

---

## 2. `RequestOptions` (`request.hpp`)

| Field | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `params` | `QueryParams` (`vector<pair<string,string>>`) | `{}` | Query string parameters appended to URL. |
| `headers` | `CaseInsensitiveMap` | `{}` | Custom HTTP headers (validated for CRLF). |
| `cookies` | `map<string, string>` | `{}` | Per-request cookies merged with `Session::cookies`. |
| `data` | `string` | `""` | Raw request body. |
| `form` | `FormFields` (`vector<pair<string,string>>`) | `{}` | URL-encoded form fields (`application/x-www-form-urlencoded`) or multipart fields when `files` is non-empty. |
| `json` | `Json` | `Null` | JSON payload (used when `has_json == true` and `data`/`form` are empty). |
| `has_json` | `bool` | `false` | Enables `json` serialization. |
| `files` | `vector<FormFile>` | `{}` | Multipart file attachments (`multipart/form-data`). |
| `auth_user` / `auth_pass` / `has_basic_auth` | `string` / `string` / `bool` | `""` / `""` / `false` | Per-request HTTP Basic Auth credentials. |
| `timeout_ms` | `int` | `30000` | Default timeout in ms (`0` = infinite). |
| `connect_timeout_ms` / `read_timeout_ms` | `int` | `-1` | Override connect/read timeouts (`-1` inherits `timeout_ms`). |
| `allow_redirects` | `bool` | `true` | Follow `3xx` redirects (`false` for `head()`). |
| `stream` | `bool` | `false` | Defer body reading; use `iter_content()` / `iter_lines()`. |
| `verify_ssl` | `bool` | `true` | Verify server TLS certificate & hostname. |
| `ca_bundle` | `string` | `""` | Custom CA bundle PEM path. |
| `client_cert` / `client_key` | `string` | `""` | Client mTLS certificate and private key paths. |
| `proxies` | `map<string, string>` | `{}` | Proxy map (`"http"`, `"https"`, `"all"`, `"no_proxy"`, `"scheme://host"`). Supports `http://`, `https://`, `socks4://`, `socks4a://`, `socks5://`, `socks5h://` (with optional `user:pass@`). |

---

## 3. `Session` (`session.hpp`)

### Public Fields
- `CaseInsensitiveMap headers` — Default headers (`User-Agent`, `Accept`, `Accept-Encoding` if zlib, `Connection: keep-alive`).
- `CookieJar cookies` — Persistent cookie jar.
- `QueryParams params` — Default query parameters.
- `std::shared_ptr<AuthBase> auth` — Default auth handler.
- `HookRegistry hooks` — Session-level response hooks.
- `bool verify_ssl = true`, `std::string ca_bundle`, `std::string client_cert`, `std::string client_key`.
- `int max_redirects = 30`, `bool stream = false`, `bool trust_env = true`.

### Methods
- `void mount(const std::string& prefix, std::shared_ptr<BaseAdapter> adapter)`
- `std::shared_ptr<BaseAdapter> get_adapter(const std::string& url) const`
- `PreparedRequest prepare_request(const Request& req) const`
- `Response send(const PreparedRequest& prep, const RequestOptions& opts = {})`
- `Response request(...)`, `get(...)`, `post(...)`, `put(...)`, `patch(...)`, `del(...)`, `head(...)`, `options(...)`
- `void close()`
- `static bool should_strip_auth(const Url& old_url, const Url& new_url)`

---

## 4. `Request` & `PreparedRequest` (`request.hpp`)

- `Request::prepare()` → `PreparedRequest`
- `PreparedRequest` fields: `method`, `url`, `parsed_url` (`Url`), `headers` (`CaseInsensitiveMap`), `body`.
- `PreparedRequest::path_url()` → returns `path[?query]`.
- `PreparedRequest::prepare(...)` → runs `prepare_method`, `prepare_url`, `prepare_headers`, `prepare_cookies`, `prepare_body`, `prepare_auth`.

---

## 5. `Response` (`response.hpp`)

| Member / Method | Return / Type | Description |
| :--- | :--- | :--- |
| `status_code` | `int` | HTTP status code (e.g. `200`, `404`). |
| `reason` | `std::string` | Status reason phrase (e.g. `"OK"`). |
| `url` | `std::string` | Final URL after any redirects. |
| `headers` | `CaseInsensitiveMap` | Case-insensitive response headers. |
| `raw_set_cookies` | `vector<string>` | Raw `Set-Cookie` header values. |
| `body` | `std::string` | Raw (decompressed) response body bytes as received. |
| `encoding` | `std::string` | Detected charset from `Content-Type`. |
| `elapsed_ms` | `double` | Time in milliseconds for request send + header arrival. |
| `request` | `PreparedRequest` | The `PreparedRequest` that produced this response. |
| `history` | `vector<Response>` | Intermediate redirect/auth-retry responses (oldest first). |
| `ok()` | `bool` | `true` if `200 <= status_code < 400`. |
| `is_redirect()` / `is_permanent_redirect()` | `bool` | Checks `Location` header + redirect status codes. |
| `next()` | `const PreparedRequest*` | Next redirect `PreparedRequest` when `allow_redirects == false` (else `nullptr`). |
| `links()` | `map<string, map<string,string>>` | Parsed RFC 8288 `Link` headers keyed by `rel` (or `url`). |
| `raise_for_status()` | `void` | Throws `HTTPError` on `4xx` or `5xx`. |
| `text()` | `const std::string&` | Loads & decompresses body (`gzip`/`deflate`), then transcodes non-UTF-8 `encoding` (`ISO-8859-1`, `Windows-1252`, `UTF-16LE/BE`, `UTF-32LE/BE`, `UTF-8-SIG`) to UTF-8 via `encoding::to_utf8()` while keeping `body` raw. |
| `json()` | `Json` | Transcodes via `encoding` (or `guess_json_utf(body)` if `encoding` is empty) to UTF-8 and parses JSON (`JSONDecodeError` on invalid JSON). |
| `iter_content(chunk_size, cb)` | `void` | Streams body in chunks; return `false` from `cb` to stop early. |
| `iter_lines(cb, chunk_size = 512)` | `void` | Streams body line-by-line (strips `\r\n` / `\n`). |
| `close()` | `void` | Releases/closes underlying stream if open. |
| `encoding_from_headers(hdrs)` | `std::string` | Static helper extracting charset from `Content-Type`. |
| `guess_json_utf(data)` | `std::string` | Static helper detecting UTF-8/16/32 BOM or null-byte pattern. |

---

## 6. `CookieJar` (`cookies.hpp`)

- `set(name, value, domain="", path="/", secure=false, http_only=false)`
- `get(name, default_val="", domain="", path="")`
- `contains(name)`, `remove(name, domain="", path="")`, `clear()`, `size()`, `to_dict()`
- `extract_from_response(req_url, raw_set_cookies)` (supports `Max-Age`, `Expires=`, `Domain`, `Path`, `Secure`, `HttpOnly`)
- `cookie_header_for(url)`

---

## 7. Authentication (`auth.hpp`) & Hooks (`hooks.hpp`)

- `AuthBase`: `apply(PreparedRequest&)`, `on_response(Response&, resend_fn)`
- `HTTPBasicAuth(user, pass)`, `HTTPProxyAuth(user, pass)`, `BearerAuth(token)`, `HTTPDigestAuth(user, pass)`
- `HookRegistry`: `on_response(ResponseHook)`, `dispatch_response(Response&)`, `merge(session_hooks, request_hooks)`

---

## 8. Transport & Pooling (`connection.hpp`, `pool.hpp`, `adapter.hpp`)

- `ByteStream`: `read(buf, len, timeout_ms)`, `write_all(buf, len)`, `is_alive()`, `close()`
- `TcpTlsConnection`: `connect(...)`, `upgrade_to_tls(...)`
- `ConnectionPool(max_pools = 10, maxsize_per_pool = 10)`: `borrow(PoolKey)`, `put(PoolKey, conn)`, `clear()`, `idle_count(PoolKey)`
- `BaseAdapter`: `send(PreparedRequest, RequestOptions)`, `close()`
- `HTTPAdapter(pool_connections = 10, pool_maxsize = 10, max_retries = 0)`

---

## 9. `CaseInsensitiveMap`, `codes`, `Json`, `Url`, & Exceptions

- `CaseInsensitiveMap` (`structures.hpp`): `set`, `operator[]`, `contains`, `get`, `at`, `erase`, `clear`, `size`, `empty`, `begin`/`end`.
- `codes` (`structures.hpp`): `continue_status (100)`, `ok (200)`, `created (201)`, `no_content (204)`, `moved_permanently (301)`, `found (302)`, `see_other (303)`, `not_modified (304)`, `temporary_redirect (307)`, `permanent_redirect (308)`, `bad_request (400)`, `unauthorized (401)`, `forbidden (403)`, `not_found (404)`, `too_many_requests (429)`, `internal_server_error (500)`, `bad_gateway (502)`, `service_unavailable (503)`, `gateway_timeout (504)`, etc.
- `Json` (`json.hpp`): `Null`, `Bool`, `Int`, `Double`, `String`, `Array`, `Object`; `Json::parse()`, `dump(indent)`, `is_*()`, `as_*()`, `contains()`, `size()`, `empty()`, `push_back()`, `operator[]`.
- `Url` (`url.hpp`): `Url::parse()`, `encode_idna_host()`, `resolve_relative()`, `append_query_params()`, `path_url()`, `defrag_auth()`, `to_string()`, `requote_uri()`.
- Exceptions (`exceptions.hpp`): `RequestException` → `InvalidJSONError` (`JSONDecodeError`), `HTTPError`, `ConnectionError` (`ProxyError`, `SSLError`), `Timeout` (`ConnectTimeout`, `ReadTimeout`), `URLRequired`, `TooManyRedirects`, `MissingSchema`, `InvalidSchema`, `InvalidURL` (`InvalidProxyURL`), `InvalidHeader`, `ChunkedEncodingError`, `ContentDecodingError`, `StreamConsumedError`, `RetryError`, `UnrewindableBodyError`.
