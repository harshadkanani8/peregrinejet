<table align="center"> <tr> <td align="center"> <img src="docs-site/assets/logo.svg" width="80" height="80" alt="PeregrineJet Logo"> </td> <td align="center"> <h1>PeregrineJet</h1> </td> </tr> </table>

# PeregrineJet -- Modern C++ HTTP Client

[![Design](https://img.shields.io/badge/Architecture-Header--Only-success.svg)](#-repository-architecture)
[![Tests](https://img.shields.io/badge/Tests-42%2F42%20Passed-brightgreen.svg)](tests/)
[![Platforms](https://img.shields.io/badge/Platforms-Linux%20%7C%20macOS%20%7C%20Windows-lightgrey.svg)](#-build--testing)
[![License](https://img.shields.io/badge/License-Apache%202.0-blue.svg)](LICENSE)

> **PeregrineJet** is a header-only, modular, and high-performance C++ HTTP/HTTPS client library designed as the companion client to the **Peregrine++** web framework.

---

## Key Features

- **Header-Only Simplicity**: Include `<peregrinejet/peregrinejet.hpp>` and compile with OpenSSL + Threads.
- **Ergonomic Stateless & Stateful API**: Stateless `pj::get()`, `pj::post()`, `pj::put()`, `pj::patch()`, `pj::del()`, `pj::head()`, `pj::options()` plus stateful `pj::Session`.
- **Two-Stage Request Model**: `Request` → `PreparedRequest` (`method` → `url` → `headers` → `cookies` → `body` → `auth`).
- **Connection Pooling & Keep-Alive**: Thread-safe `ConnectionPool` inside `HTTPAdapter`.
- **TLS, Proxies & mTLS**: OpenSSL SNI, hostname/IP verification, custom CA bundles, client certificates, HTTP/`CONNECT` proxies, **SOCKS4 / SOCKS4a / SOCKS5 / SOCKS5h** proxies (with RFC 1929 auth), and `NO_PROXY` CIDR bypass.
- **Automatic Encoding & Compression**: Transparent `gzip`/`deflate` decompression and pure C++ UTF-8 transcoding (`ISO-8859-1`, `Windows-1252`, `UTF-16LE/BE`, `UTF-32LE/BE`, `UTF-8-SIG`) in `Response::text()` & `Response::json()`.
- **Cookies, Auth & Redirects**: `CookieJar` (RFC 6265), `Basic`/`Bearer`/`Digest` auth, automatic redirect resolution (`301`/`302`/`303`/`307`/`308`) with cross-host `Authorization` stripping.
- **Sans-I/O Testability**: Pluggable `BaseAdapter` interface with an in-memory `MockAdapter` for fast, socket-free unit tests.

---

## 60-Second Quick Start

```cpp
#include <iostream>
#include "peregrinejet/peregrinejet.hpp"

int main() {
    pj::Session s;
    pj::Json payload = pj::Json::object();
    payload["hello"] = "PeregrineJet";

    pj::Response res = s.post("https://httpbin.org/post", payload);
    res.raise_for_status();
    std::cout << res.json().dump(2) << "\n";
    return 0;
}
```

---

## Repository Architecture

```text
peregrinejet/
├── CMakeLists.txt
├── LICENSE
├── NOTICE
├── THIRD_PARTY_LICENSES.md
├── README.md
├── include/peregrinejet/
│   ├── peregrinejet.hpp        # Master header (includes all modules)
│   ├── common.hpp              # String helpers, Base64, URL encoding, CRLF validation
│   ├── structures.hpp          # CaseInsensitiveMap & HTTP status codes
│   ├── exceptions.hpp          # RequestException hierarchy
│   ├── json.hpp                # Recursive-descent JSON parser & serializer
│   ├── url.hpp                 # RFC 3986 URL parser & relative resolver
│   ├── compression.hpp         # Optional zlib gzip & deflate decompression
│   ├── env.hpp                 # Env proxies, NO_PROXY CIDR, CA bundle, .netrc
│   ├── multipart.hpp           # RFC 7578 multipart/form-data encoder
│   ├── encoding.hpp            # Pure C++ UTF-8 transcoder (Latin-1/1252/UTF-16/32)
│   ├── request.hpp             # Request, RequestOptions, PreparedRequest
│   ├── response.hpp            # Response & streaming iterators
│   ├── wire.hpp                # Sans-I/O HTTP/1.1 serializer & chunked parser
│   ├── cookies.hpp             # Thread-safe RFC 6265 CookieJar
│   ├── hooks.hpp               # Response hook registry
│   ├── auth.hpp                # Basic, Proxy, Bearer, Digest auth
│   ├── connection.hpp          # ByteStream + POSIX/OpenSSL TcpTlsConnection
│   ├── pool.hpp                # Thread-safe ConnectionPool
│   ├── adapter.hpp             # BaseAdapter & HTTPAdapter
│   ├── session.hpp             # Session & redirect resolver
│   └── api.hpp                 # Top-level stateless HTTP functions
├── examples/                   # 5 standalone example applications
├── tests/                      # 42 unit & loopback integration tests
└── docs/                       # Architecture, User Guide, and API Reference
```

---

## Build & Testing

```bash
# Build and run unit tests
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure

# Build all examples
cmake -B build_examples -S examples
cmake --build build_examples
```

---

## Documentation

- [User Guide](docs/user_guide.md)
- [API Reference](docs/api_reference.md)
- [Appendix: Abbreviations & Acronyms](docs/appendix.md)

---

## License

Licensed under the **Apache License, Version 2.0**. See [LICENSE](LICENSE) for details.
