#include <arpa/inet.h>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

#ifdef PEREGRINEJET_HAS_ZLIB
#include <zlib.h>
#endif

#include "mock_adapter.hpp"
#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

// ----------------------------------------------------------------------------
// CookieJar: Expires= HTTP-date parsing (RFC 1123 & past-date deletion)
// ----------------------------------------------------------------------------
PJ_TEST(CookieJarExpiresHttpDate) {
    pj::CookieJar jar;
    pj::Url u = pj::Url::parse("https://example.com/");

    jar.extract_from_response(u, {
        "future=1; Expires=Wed, 21 Oct 2037 07:28:00 GMT; Path=/",
        "past=0; Expires=Wed, 21 Oct 2015 07:28:00 GMT; Path=/"
    });

    PJ_ASSERT_TRUE(jar.contains("future"));
    PJ_ASSERT_EQ(jar.get("future"), std::string("1"));
    PJ_ASSERT_TRUE(!jar.contains("past"));
}

// ----------------------------------------------------------------------------
// IDNA Punycode Encoding (RFC 3492)
// ----------------------------------------------------------------------------
PJ_TEST(UrlIdnaPunycode) {
    pj::Url u = pj::Url::parse("https://m\xC3\xBCnchen.de/path");
    PJ_ASSERT_EQ(u.host, std::string("xn--mnchen-3ya.de"));
    PJ_ASSERT_EQ(u.to_string(), std::string("https://xn--mnchen-3ya.de/path"));
}

// ----------------------------------------------------------------------------
// Response: links(), next(), encoding, guess_json_utf()
// ----------------------------------------------------------------------------
PJ_TEST(ResponseLinksNextAndEncoding) {
    pj::Response res;
    res.headers.set("Content-Type", "text/html; charset=\"utf-8\"");
    res.headers.set("Link",
        "<https://api.example.com/items?page=2>; rel=\"next\", "
        "<https://api.example.com/items?page=5>; rel=\"last\"");

    PJ_ASSERT_EQ(pj::Response::encoding_from_headers(res.headers), std::string("utf-8"));
    auto l = res.links();
    PJ_ASSERT_EQ(l["next"]["url"], std::string("https://api.example.com/items?page=2"));
    PJ_ASSERT_EQ(l["last"]["url"], std::string("https://api.example.com/items?page=5"));

    PJ_ASSERT_EQ(pj::Response::guess_json_utf("\xEF\xBB\xBF{\"a\":1}"), std::string("utf-8-sig"));
    PJ_ASSERT_EQ(pj::Response::guess_json_utf(std::string("\x00{\x00\"", 4)), std::string("utf-16-be"));

    // Response::next() populated when allow_redirects=false
    auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
        [](const pj::PreparedRequest&, const pj::RequestOptions&) -> pj::Response {
            pj::Response r;
            r.status_code = 302;
            r.headers.set("Location", "/step2");
            r.content_consumed = true;
            return r;
        });

    pj::Session s;
    s.mount("https://", mock);
    pj::RequestOptions opts;
    opts.allow_redirects = false;
    pj::Response r302 = s.get("https://example.com/step1", opts);
    PJ_ASSERT_TRUE(r302.next() != nullptr);
    PJ_ASSERT_EQ(r302.next()->url, std::string("https://example.com/step2"));
}

// ----------------------------------------------------------------------------
// Proxy & NO_PROXY Resolution
// ----------------------------------------------------------------------------
PJ_TEST(ProxySelectionAndNoProxyBypass) {
    PJ_ASSERT_TRUE(pj::env::should_bypass_proxies(pj::Url::parse("http://192.168.1.50/api"), "192.168.1.0/24"));
    PJ_ASSERT_TRUE(!pj::env::should_bypass_proxies(pj::Url::parse("http://10.0.0.1/api"), "192.168.1.0/24"));
    PJ_ASSERT_TRUE(pj::env::should_bypass_proxies(pj::Url::parse("https://api.internal.local/v1"), ".internal.local"));

    std::map<std::string, std::string> proxies = {
        {"http://special.com", "http://127.0.0.1:9000"},
        {"http", "http://127.0.0.1:8080"},
        {"all", "http://127.0.0.1:3128"}
    };
    PJ_ASSERT_EQ(pj::env::select_proxy(pj::Url::parse("http://special.com/x"), proxies),
                 std::string("http://127.0.0.1:9000"));
    PJ_ASSERT_EQ(pj::env::select_proxy(pj::Url::parse("http://other.com/x"), proxies),
                 std::string("http://127.0.0.1:8080"));
    PJ_ASSERT_EQ(pj::env::select_proxy(pj::Url::parse("https://other.com/x"), proxies),
                 std::string("http://127.0.0.1:3128"));
}

// ----------------------------------------------------------------------------
// Gzip Decompression (when ZLIB is available)
// ----------------------------------------------------------------------------
#ifdef PEREGRINEJET_HAS_ZLIB
PJ_TEST(GzipResponseDecompression) {
    std::string plain = "{\"compressed\":true,\"msg\":\"hello peregrinejet\"}";
    z_stream zs;
    std::memset(&zs, 0, sizeof(zs));
    PJ_ASSERT_EQ(::deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY), Z_OK);
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(plain.data()));
    zs.avail_in = static_cast<uInt>(plain.size());

    char outbuf[1024];
    zs.next_out = reinterpret_cast<Bytef*>(outbuf);
    zs.avail_out = sizeof(outbuf);
    PJ_ASSERT_EQ(::deflate(&zs, Z_FINISH), Z_STREAM_END);
    std::string gz(outbuf, zs.total_out);
    ::deflateEnd(&zs);

    pj::CaseInsensitiveMap hdrs;
    hdrs.set("Content-Encoding", "gzip");
    std::string decoded = pj::compression::decompress_body(hdrs, gz);
    PJ_ASSERT_EQ(decoded, plain);
}
#endif

// ----------------------------------------------------------------------------
// Live Loopback: Streaming Chunked Response + HTTP Proxy Forwarding
// ----------------------------------------------------------------------------
PJ_TEST(LiveChunkedStreamingAndHttpProxy) {
    int srv_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    PJ_ASSERT_TRUE(srv_fd >= 0);
    int opt = 1;
    ::setsockopt(srv_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    PJ_ASSERT_EQ(::bind(srv_fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)), 0);
    PJ_ASSERT_EQ(::listen(srv_fd, 4), 0);
    socklen_t alen = sizeof(addr);
    PJ_ASSERT_EQ(::getsockname(srv_fd, reinterpret_cast<struct sockaddr*>(&addr), &alen), 0);
    int port = ::ntohs(addr.sin_port);

    std::string observed_proxy_target;
    std::thread srv([srv_fd, &observed_proxy_target]() {
        // 1. Serve chunked streaming response
        int c1 = ::accept(srv_fd, nullptr, nullptr);
        if (c1 >= 0) {
            char buf[4096];
            ::recv(c1, buf, sizeof(buf), 0);
            std::string resp =
                "HTTP/1.1 200 OK\r\n"
                "Transfer-Encoding: chunked\r\n"
                "Connection: close\r\n\r\n"
                "6\r\nfirst\n\r\n"
                "7\r\nsecond\n\r\n"
                "0\r\n\r\n";
            ::send(c1, resp.data(), resp.size(), 0);
            ::close(c1);
        }
        // 2. Act as HTTP proxy and record request-target
        int c2 = ::accept(srv_fd, nullptr, nullptr);
        if (c2 >= 0) {
            char buf[4096];
            ssize_t n = ::recv(c2, buf, sizeof(buf), 0);
            if (n > 0) {
                std::string raw(buf, static_cast<size_t>(n));
                size_t crlf = raw.find("\r\n");
                observed_proxy_target = raw.substr(0, crlf);
            }
            std::string resp =
                "HTTP/1.1 200 OK\r\n"
                "Content-Length: 2\r\n"
                "Connection: close\r\n\r\nok";
            ::send(c2, resp.data(), resp.size(), 0);
            ::close(c2);
        }
        ::close(srv_fd);
    });

    pj::Session s;
    std::ostringstream url1;
    url1 << "http://127.0.0.1:" << port << "/chunked";
    pj::RequestOptions sopts;
    sopts.stream = true;
    pj::Response r1 = s.get(url1.str(), sopts);

    std::vector<std::string> lines;
    r1.iter_lines([&](const std::string& line) -> bool {
        lines.push_back(line);
        return true;
    }, 4);
    PJ_ASSERT_EQ(lines.size(), static_cast<size_t>(2));
    PJ_ASSERT_EQ(lines[0], std::string("first"));
    PJ_ASSERT_EQ(lines[1], std::string("second"));

    // Proxy forwarding test (full URL in request line)
    std::ostringstream proxy_url;
    proxy_url << "http://127.0.0.1:" << port;
    pj::RequestOptions popts;
    popts.proxies["http"] = proxy_url.str();
    pj::Response r2 = s.get("http://target.example.com/resource?x=1", popts);
    PJ_ASSERT_EQ(r2.text(), std::string("ok"));

    srv.join();
    PJ_ASSERT_EQ(observed_proxy_target, std::string("GET http://target.example.com/resource?x=1 HTTP/1.1"));
}

// ----------------------------------------------------------------------------
// .netrc Auth Lookup & Redirect -> 401 Digest Retry
// ----------------------------------------------------------------------------
PJ_TEST(NetrcAuthAndRedirectToDigest) {
    // Write a temporary .netrc file and point NETRC env var to it
    std::string tmp_netrc = "/tmp/peregrinejet_test_netrc";
    {
        std::ofstream out(tmp_netrc.c_str());
        out << "machine netrc.example.com login alice password s3cr3t\n";
    }
    ::setenv("NETRC", tmp_netrc.c_str(), 1);

    std::string u, p;
    bool found = pj::env::get_netrc_auth(pj::Url::parse("https://netrc.example.com/api"), u, p);
    ::unsetenv("NETRC");
    std::remove(tmp_netrc.c_str());

    PJ_ASSERT_TRUE(found);
    PJ_ASSERT_EQ(u, std::string("alice"));
    PJ_ASSERT_EQ(p, std::string("s3cr3t"));

    // 302 redirect followed by 401 Digest challenge on target
    auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
        [](const pj::PreparedRequest& req, const pj::RequestOptions&) -> pj::Response {
            pj::Response r;
            r.content_consumed = true;
            if (req.parsed_url.path == "/start") {
                r.status_code = 302;
                r.headers.set("Location", "/protected");
                return r;
            }
            if (!req.headers.contains("Authorization")) {
                r.status_code = 401;
                r.headers.set("WWW-Authenticate", "Digest realm=\"r\", qop=\"auth\", nonce=\"n1\"");
                return r;
            }
            r.status_code = 200;
            r.body = "digest_after_redirect";
            return r;
        });

    pj::Session s;
    s.mount("https://", mock);
    s.auth = std::make_shared<pj::HTTPDigestAuth>("bob", "pw");
    pj::Response res = s.get("https://example.com/start");
    PJ_ASSERT_EQ(res.status_code, 200);
    PJ_ASSERT_EQ(res.text(), std::string("digest_after_redirect"));
}
