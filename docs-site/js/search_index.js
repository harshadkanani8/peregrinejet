const PEREGRINE_SEARCH_INDEX = [
  {
    "id": "overview",
    "title": "Overview & Client Philosophy",
    "category": "Getting Started",
    "snippet": "Header-only C++ HTTP/1.1 & HTTPS client, built as the companion to Peregrine++.",
    "keywords": [
      "c++",
      "header-only",
      "http client",
      "overview",
      "sans-io",
      "http",
      "https"
    ]
  },
  {
    "id": "quickstart",
    "title": "Quickstart (Complete Guide)",
    "category": "Getting Started",
    "snippet": "Make requests, URL params, JSON/binary content, custom headers, forms, multipart files, status codes, cookies, redirects, and timeouts.",
    "keywords": [
      "quickstart",
      "hello world",
      "pj::get",
      "pj::post",
      "params",
      "headers",
      "cookies",
      "redirects",
      "timeouts",
      "multipart"
    ]
  },
  {
    "id": "download",
    "title": "Download & Project Integration",
    "category": "Getting Started",
    "snippet": "Step-by-step CMake, FetchContent, direct include, and g++ setup to integrate PeregrineJet into your C++ project.",
    "keywords": [
      "download",
      "install",
      "cmake",
      "fetchcontent",
      "find_package",
      "zlib",
      "openssl",
      "add_subdirectory",
      "apt"
    ]
  },
  {
    "id": "architecture",
    "title": "5-Layer Architecture & Lifecycle",
    "category": "Getting Started",
    "snippet": "End-to-end 10-step request pipeline from Session::request() through PreparedRequest, HTTPAdapter, and HttpResponseParser.",
    "keywords": [
      "architecture",
      "lifecycle",
      "sans-io",
      "pipeline",
      "preparedrequest",
      "flow"
    ]
  },
  {
    "id": "module-session",
    "title": "Module 01: Session & Top-Level API",
    "category": "Module Reference",
    "snippet": "pj::Session persistent state, mount(), prepare_request(), redirect resolution, and stateless api.hpp.",
    "keywords": [
      "session",
      "api",
      "mount",
      "redirects",
      "should_strip_auth",
      "trust_env"
    ]
  },
  {
    "id": "module-reqres",
    "title": "Module 02: Request, PreparedRequest & Response",
    "category": "Module Reference",
    "snippet": "Full RequestOptions field reference, two-stage Request preparation, Response decoding, links(), next(), and streaming.",
    "keywords": [
      "request",
      "preparedrequest",
      "response",
      "requestoptions",
      "links",
      "next",
      "iter_lines"
    ]
  },
  {
    "id": "module-wire",
    "title": "Module 03: Sans-I/O Wire Codec & Compression",
    "category": "Module Reference",
    "snippet": "serialize_request(), incremental HttpResponseParser (Content-Length & chunked), and zlib gzip/deflate.",
    "keywords": [
      "wire",
      "parser",
      "chunked",
      "gzip",
      "deflate",
      "zlib",
      "compression"
    ]
  },
  {
    "id": "module-pool",
    "title": "Module 04: ConnectionPool, TLS & Proxies",
    "category": "Module Reference",
    "snippet": "Thread-safe ConnectionPool, OpenSSL TLS 1.2/1.3 with SNI & mTLS, HTTP proxies, and HTTPS CONNECT tunnels.",
    "keywords": [
      "pool",
      "connectionpool",
      "tls",
      "ssl",
      "sni",
      "mtls",
      "proxy",
      "connect",
      "no_proxy"
    ]
  },
  {
    "id": "module-cookies",
    "title": "Module 05: CookieJar (RFC 6265)",
    "category": "Module Reference",
    "snippet": "Thread-safe CookieJar with Set-Cookie parsing, Domain/Path matching, Secure flag, Max-Age, and Expires HTTP-dates.",
    "keywords": [
      "cookie",
      "cookiejar",
      "set-cookie",
      "expires",
      "max-age",
      "httponly",
      "secure"
    ]
  },
  {
    "id": "module-auth",
    "title": "Module 06: Authentication & Hooks",
    "category": "Module Reference",
    "snippet": "HTTPBasicAuth, BearerAuth, HTTPProxyAuth, HTTPDigestAuth (401 retry), .netrc lookup, and HookRegistry.",
    "keywords": [
      "auth",
      "basic",
      "bearer",
      "digest",
      "netrc",
      "hooks",
      "401"
    ]
  },
  {
    "id": "module-json",
    "title": "Module 07: Json AST, Url (IDNA) & Multipart",
    "category": "Module Reference",
    "snippet": "Recursive-descent Json parser/serializer, RFC 3986 + RFC 3492 Punycode Url parser, and MultipartEncoder.",
    "keywords": [
      "json",
      "url",
      "idna",
      "punycode",
      "multipart",
      "formfile",
      "upload"
    ]
  },
  {
    "id": "guide-rest",
    "title": "Guide: REST JSON Client",
    "category": "Feature Guides",
    "snippet": "Building clean RESTful JSON API clients with persistent Session, headers, timeouts, and error handling.",
    "keywords": [
      "guide",
      "rest",
      "json",
      "post",
      "put",
      "raise_for_status"
    ]
  },
  {
    "id": "guide-proxies",
    "title": "Guide: Proxies, NO_PROXY & mTLS",
    "category": "Feature Guides",
    "snippet": "Configuring HTTP/HTTPS CONNECT proxies, CIDR NO_PROXY bypass rules, custom CA bundles, and mTLS client certs.",
    "keywords": [
      "proxy",
      "connect",
      "no_proxy",
      "cidr",
      "mtls",
      "ca_bundle",
      "verify_ssl"
    ]
  },
  {
    "id": "guide-streaming",
    "title": "Guide: Streaming & Unit Testing (MockAdapter)",
    "category": "Feature Guides",
    "snippet": "Lazy chunked streaming with iter_lines() and socket-free unit testing via BaseAdapter.",
    "keywords": [
      "streaming",
      "iter_lines",
      "iter_content",
      "mockadapter",
      "testing",
      "baseadapter"
    ]
  },
  {
    "id": "guide-advanced",
    "title": "Advanced Usage (PreparedRequests, Retries, Custom Verbs)",
    "category": "Feature Guides",
    "snippet": "PreparedRequest inspection/signing, automatic retries, custom HTTP verbs, Link headers, and Transport Adapters.",
    "keywords": [
      "advanced",
      "preparedrequest",
      "retries",
      "custom verbs",
      "links",
      "adapter",
      "mount"
    ]
  },
  {
    "id": "guide-auth",
    "title": "Authentication Guide (Basic, .netrc, Digest, Bearer, Custom)",
    "category": "Feature Guides",
    "snippet": "Complete authentication guide covering HTTPBasicAuth, ~/.netrc, HTTPDigestAuth, BearerAuth, and custom AuthBase.",
    "keywords": [
      "auth",
      "basic",
      "netrc",
      "digest",
      "bearer",
      "oauth",
      "custom auth",
      "authbase"
    ]
  },
  {
    "id": "examples-hub",
    "title": "Examples Overview",
    "category": "Examples",
    "snippet": "Five standalone compiling example applications in examples/01..05.",
    "keywords": [
      "examples",
      "hub",
      "cmake",
      "tutorials"
    ]
  },
  {
    "id": "example-hello",
    "title": "Example 01: Hello GET",
    "category": "Examples",
    "snippet": "Stateless pj::get() with query parameters, timeouts, and raise_for_status().",
    "keywords": [
      "example",
      "hello",
      "get"
    ]
  },
  {
    "id": "example-rest",
    "title": "Example 02: JSON REST Client",
    "category": "Examples",
    "snippet": "Posting a Json object payload and parsing echoed JSON.",
    "keywords": [
      "example",
      "json",
      "post",
      "rest"
    ]
  },
  {
    "id": "example-sessions",
    "title": "Example 03: Sessions & Cookies",
    "category": "Examples",
    "snippet": "Automatic cookie extraction across redirects using pj::Session.",
    "keywords": [
      "example",
      "session",
      "cookies"
    ]
  },
  {
    "id": "example-auth",
    "title": "Example 04: Auth & Response Hooks",
    "category": "Examples",
    "snippet": "BearerAuth and Session::hooks.on_response() telemetry logging.",
    "keywords": [
      "example",
      "auth",
      "bearer",
      "hooks"
    ]
  },
  {
    "id": "example-uploads",
    "title": "Example 05: Streaming & Multipart Uploads",
    "category": "Examples",
    "snippet": "Line-by-line streaming with iter_lines() and FormFile multipart upload.",
    "keywords": [
      "example",
      "streaming",
      "upload",
      "multipart"
    ]
  },
  {
    "id": "roadmap",
    "title": "Roadmap & Compatibility",
    "category": "Reference",
    "snippet": "v1.0.0 completed features, test coverage, and planned v1.1+ enhancements.",
    "keywords": [
      "roadmap",
      "v1.0.0",
      "v1.1",
      "http2",
      "socks5",
      "windows"
    ]
  },
  {
    "id": "api-reference",
    "title": "Master API Reference Catalog (4.1 Developer Interface)",
    "category": "Reference",
    "snippet": "Exhaustive Sphinx-style documentation of every public function, class, method, parameter, return type, status code, and exception.",
    "keywords": [
      "api",
      "reference",
      "catalog",
      "exceptions",
      "codes",
      "requestoptions",
      "methods",
      "functions",
      "parameters"
    ]
  },
  {
    "id": "faq",
    "title": "FAQ & Troubleshooting",
    "category": "Reference",
    "snippet": "Common questions on thread safety, TLS verification, character encodings, SOCKS proxies, and API design.",
    "keywords": [
      "faq",
      "troubleshooting",
      "thread",
      "encoding",
      "socks5h",
      "del",
      "api"
    ]
  },
  {
    "id": "appendix",
    "title": "Appendix: Abbreviations & Acronyms",
    "category": "Reference",
    "snippet": "Complete glossary of short forms, acronyms, and abbreviations used across PeregrineJet (HTTP, TLS, mTLS, SNI, CIDR, IDNA, RAII, RFC, and more).",
    "keywords": [
      "appendix",
      "abbreviations",
      "acronyms",
      "glossary",
      "short form",
      "full form",
      "http",
      "tls",
      "mtls",
      "sni",
      "cidr",
      "idna",
      "raii",
      "rfc",
      "socks",
      "spdx"
    ]
  }
];
