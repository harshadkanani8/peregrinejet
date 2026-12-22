# Third-Party Licenses & Dependencies

**PeregrineJet** is a header-only C++11 HTTP/HTTPS client library that does not vendor or bundle third-party source code. It links against or integrates with the external libraries and operating system components listed below.

Third-party components remain subject to their respective licenses. Nothing in the PeregrineJet license (`Apache-2.0`) overrides, modifies, or alters the terms of any third-party license.

---

## External Dependencies

### 1. OpenSSL *(Required)*

PeregrineJet uses OpenSSL (`OpenSSL::SSL` and `OpenSSL::Crypto`) in:
- `include/peregrinejet/connection.hpp` — TLS 1.2+ transport security, SNI, hostname/IP SAN verification, custom CA bundles, and mutual TLS (mTLS) client certificates.
- `include/peregrinejet/auth.hpp` — HTTP Digest authentication hashing (`EVP` `MD5`/`MD5-SESS`/`SHA`/`SHA-256`/`SHA-512`) and cryptographic nonce generation (`RAND_bytes`).
- `tests/test_phase7.cpp` — Generating temporary X.509 certificates for loopback TLS tests.

- **OpenSSL 3.0 and newer**: Licensed under the **Apache License, Version 2.0** (`Apache-2.0`).
- **OpenSSL 1.1.1 (legacy LTS)**: Licensed under the **Dual OpenSSL and SSLeay License**.
- **Website**: [https://www.openssl.org/](https://www.openssl.org/)
- **Source Repository**: [https://github.com/openssl/openssl](https://github.com/openssl/openssl)

---

### 2. zlib *(Optional)*

When detected by CMake (`ZLIB_FOUND`, enabling `PEREGRINEJET_HAS_ZLIB=1`), PeregrineJet links against `ZLIB::ZLIB` in `include/peregrinejet/compression.hpp` (and `tests/test_phase6.cpp`) for automatic `gzip`, `x-gzip`, and `deflate` HTTP response body decompression.

- **License**: **zlib License** (`Zlib`) — permissive, allows commercial and open-source use with minimal conditions.
- **Website**: [https://zlib.net/](https://zlib.net/)
- **Source Repository**: [https://github.com/madler/zlib](https://github.com/madler/zlib)

---

### 3. POSIX Threads (`pthreads`) *(Required via C++11 Threads)*

PeregrineJet links against `Threads::Threads` to back standard C++11 synchronization and threading primitives (`std::mutex` / `std::lock_guard` for thread-safe `ConnectionPool`, `CookieJar`, and `HTTPDigestAuth`, and `std::thread` in loopback tests).

- **Linux (glibc)**: Distributed under the **GNU Lesser General Public License v2.1 or later** (`LGPL-2.1-or-later`) with the standard runtime system library exception.
- **macOS / BSD**: Provided as part of the operating system's standard C runtime.
- **Windows (MinGW-w64 / winpthreads)**: Distributed under **MIT / BSD-style** permissive licenses.
- **Reference**: [https://sourceware.org/pthreads-win32/](https://sourceware.org/pthreads-win32/)

---

### 4. Windows Sockets 2 (`ws2_32`) *(Windows Only)*

On Microsoft Windows platforms (`WIN32`), PeregrineJet links against the system-provided Winsock2 library (`ws2_32.dll` / `ws2_32.lib`) in `include/peregrinejet/connection.hpp` for TCP socket communication.

- **Provider**: Microsoft Corporation
- **License**: Standard Microsoft Windows OS System Component

---

## Summary Table

| Component | Requirement | SPDX / License | Used By |
| :--- | :--- | :--- | :--- |
| **OpenSSL** | Required | `Apache-2.0` (3.x) / Dual OpenSSL+SSLeay (1.1.1) | `connection.hpp`, `auth.hpp`, `tests/test_phase7.cpp` |
| **zlib** | Optional (`PEREGRINEJET_HAS_ZLIB`) | `Zlib` | `compression.hpp`, `tests/test_phase6.cpp` |
| **Threads (`pthreads`)** | Required | OS / Runtime (`LGPL-2.1-or-later` w/ exception on glibc; MIT/BSD on winpthreads) | `pool.hpp`, `cookies.hpp`, `auth.hpp`, tests |
| **Winsock2 (`ws2_32`)** | Windows only | Microsoft Windows OS System Component | `connection.hpp` |