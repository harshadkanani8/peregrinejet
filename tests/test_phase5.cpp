#include <arpa/inet.h>
#include <cstring>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

#include "mock_adapter.hpp"
#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

// ----------------------------------------------------------------------------
// Session: Mount, Headers, Cookies, Redirects & Auth Stripping
// ----------------------------------------------------------------------------
PJ_TEST(SessionRedirectsAndAuthStripping) {
    auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
        [](const pj::PreparedRequest& req, const pj::RequestOptions&) -> pj::Response {
            pj::Response r;
            r.content_consumed = true;

            if (req.parsed_url.host == "a.example.com" && req.parsed_url.path == "/login") {
                r.status_code = pj::codes::found;  // 302
                r.reason = "Found";
                r.headers.set("Location", "https://b.example.com/dashboard");
                r.raw_set_cookies.push_back("tok=secret; Domain=example.com; Path=/");
                return r;
            }
            if (req.parsed_url.host == "b.example.com" && req.parsed_url.path == "/dashboard") {
                r.status_code = pj::codes::ok;
                r.reason = "OK";
                r.body = "{\"method\":\"" + req.method + "\","
                         "\"has_auth\":" + (req.headers.contains("Authorization") ? "true" : "false") + ","
                         "\"cookie\":\"" + req.headers.get("Cookie") + "\"}";
                return r;
            }
            r.status_code = 404;
            return r;
        });

    pj::Session s;
    s.mount("https://", mock);
    s.auth = std::make_shared<pj::BearerAuth>("my-secret-token");

    pj::RequestOptions opts;
    opts.data = "user=harshad";
    pj::Response res = s.post("https://a.example.com/login", opts);

    PJ_ASSERT_EQ(res.status_code, 200);
    PJ_ASSERT_EQ(res.history.size(), static_cast<size_t>(1));
    PJ_ASSERT_EQ(res.history[0].status_code, 302);

    pj::Json j = res.json();
    // 302 POST -> GET
    PJ_ASSERT_EQ(j["method"].as_string(), std::string("GET"));
    // Cross-host redirect must strip Authorization!
    PJ_ASSERT_TRUE(!j["has_auth"].as_bool());
    // Domain=example.com cookie must persist to b.example.com
    PJ_ASSERT_EQ(j["cookie"].as_string(), std::string("tok=secret"));
}

PJ_TEST(SessionTemporaryRedirectPreservesMethodAndBody) {
    auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
        [](const pj::PreparedRequest& req, const pj::RequestOptions&) -> pj::Response {
            pj::Response r;
            r.content_consumed = true;
            if (req.parsed_url.path == "/old") {
                r.status_code = pj::codes::temporary_redirect;  // 307
                r.headers.set("Location", "/new");
                return r;
            }
            r.status_code = 200;
            r.body = req.method + ":" + req.body;
            return r;
        });

    pj::Session s;
    s.mount("https://", mock);
    pj::Json payload = pj::Json::object();
    payload["k"] = "v";
    pj::Response res = s.post("https://same.example.com/old", payload);

    PJ_ASSERT_EQ(res.status_code, 200);
    PJ_ASSERT_EQ(res.text(), std::string("POST:{\"k\":\"v\"}"));
}

PJ_TEST(SessionTooManyRedirectsAndHeadDefault) {
    auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
        [](const pj::PreparedRequest&, const pj::RequestOptions&) -> pj::Response {
            pj::Response r;
            r.status_code = 302;
            r.headers.set("Location", "/loop");
            r.content_consumed = true;
            return r;
        });

    pj::Session s;
    s.mount("https://", mock);
    s.max_redirects = 3;

    // HEAD defaults allow_redirects=false
    pj::Response h = s.head("https://example.com/loop");
    PJ_ASSERT_EQ(h.status_code, 302);

    // GET follows and throws TooManyRedirects
    bool threw = false;
    try {
        s.get("https://example.com/loop");
    } catch (const pj::TooManyRedirects&) {
        threw = true;
    }
    PJ_ASSERT_TRUE(threw);
}

PJ_TEST(SessionDigestAuth401Retry) {
    int calls = 0;
    auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
        [&](const pj::PreparedRequest& req, const pj::RequestOptions&) -> pj::Response {
            ++calls;
            pj::Response r;
            r.content_consumed = true;
            if (!req.headers.contains("Authorization")) {
                r.status_code = 401;
                r.headers.set("WWW-Authenticate",
                    "Digest realm=\"api\", qop=\"auth\", nonce=\"abc123\"");
                return r;
            }
            r.status_code = 200;
            r.body = "ok";
            return r;
        });

    pj::Session s;
    s.mount("https://", mock);
    s.auth = std::make_shared<pj::HTTPDigestAuth>("bob", "pw");
    pj::Response res = s.get("https://example.com/secure");

    PJ_ASSERT_EQ(calls, 2);
    PJ_ASSERT_EQ(res.status_code, 200);
    PJ_ASSERT_EQ(res.history.size(), static_cast<size_t>(1));
    PJ_ASSERT_EQ(res.history[0].status_code, 401);
}

// ----------------------------------------------------------------------------
// Top-Level Stateless API (pj::get / pj::post) against live loopback server
// ----------------------------------------------------------------------------
PJ_TEST(TopLevelStatelessApiLiveLoopback) {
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

    std::thread server_thread([srv_fd]() {
        for (int i = 0; i < 2; ++i) {
            int cfd = ::accept(srv_fd, nullptr, nullptr);
            if (cfd < 0) break;
            char buf[4096];
            ::recv(cfd, buf, sizeof(buf), 0);
            std::string body = (i == 0) ? "{\"hello\":\"world\"}" : "{\"created\":true}";
            std::ostringstream resp;
            resp << "HTTP/1.1 " << ((i == 0) ? "200 OK" : "201 Created") << "\r\n"
                 << "Content-Type: application/json\r\n"
                 << "Content-Length: " << body.size() << "\r\n"
                 << "Connection: close\r\n\r\n"
                 << body;
            std::string s = resp.str();
            ::send(cfd, s.data(), s.size(), 0);
            ::close(cfd);
        }
        ::close(srv_fd);
    });

    std::ostringstream url_ss;
    url_ss << "http://127.0.0.1:" << port << "/items";

    pj::Response r1 = pj::get(url_ss.str());
    PJ_ASSERT_EQ(r1.status_code, 200);
    PJ_ASSERT_EQ(r1.json()["hello"].as_string(), std::string("world"));

    pj::Json payload = pj::Json::object();
    payload["item"] = "falcon";
    pj::Response r2 = pj::post(url_ss.str(), payload);
    PJ_ASSERT_EQ(r2.status_code, 201);
    PJ_ASSERT_TRUE(r2.json()["created"].as_bool());

    server_thread.join();
}
