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

namespace {

class MockByteStream : public pj::ByteStream {
public:
    explicit MockByteStream(bool alive = true) : alive_(alive) {}
    size_t read(char*, size_t, int) override { return 0; }
    void write_all(const char*, size_t) override {}
    bool is_alive() const override { return alive_; }
    void close() override {
        alive_ = false;
        closed = true;
    }
    bool alive_;
    bool closed = false;
};

}  // namespace

// ----------------------------------------------------------------------------
// ConnectionPool tests
// ----------------------------------------------------------------------------
PJ_TEST(ConnectionPoolBorrowPutAndStaleEviction) {
    pj::ConnectionPool pool(2, 2);
    pj::PoolKey key;
    key.scheme = "http";
    key.host = "example.com";
    key.port = 80;
    key.verify_ssl = true;

    auto c1 = std::make_shared<MockByteStream>(true);
    auto c2 = std::make_shared<MockByteStream>(false);  // Dead/stale
    auto c3 = std::make_shared<MockByteStream>(true);

    pool.put(key, c1);
    pool.put(key, c2);  // Should be closed & rejected immediately
    PJ_ASSERT_TRUE(c2->closed);
    PJ_ASSERT_EQ(pool.idle_count(key), static_cast<size_t>(1));

    // Mark c1 dead while sitting in pool; borrow() should skip & close it
    c1->alive_ = false;
    PJ_ASSERT_TRUE(pool.borrow(key) == nullptr);
    PJ_ASSERT_TRUE(c1->closed);

    pool.put(key, c3);
    auto borrowed = pool.borrow(key);
    PJ_ASSERT_TRUE(borrowed == c3);
    PJ_ASSERT_EQ(pool.idle_count(key), static_cast<size_t>(0));
}

// ----------------------------------------------------------------------------
// MockAdapter test
// ----------------------------------------------------------------------------
PJ_TEST(MockAdapterInMemoryRoundTrip) {
    peregrinejet_test::MockAdapter mock([](const pj::PreparedRequest& req, const pj::RequestOptions&) {
        pj::Response r;
        r.status_code = 200;
        r.reason = "OK";
        r.body = "{\"method\":\"" + req.method + "\"}";
        r.content_consumed = true;
        return r;
    });

    pj::Request req;
    req.method = "GET";
    req.url = "https://mock.local/ping";
    pj::PreparedRequest prep = req.prepare();
    pj::RequestOptions opts;

    pj::Response res = mock.send(prep, opts);
    PJ_ASSERT_EQ(res.status_code, 200);
    PJ_ASSERT_EQ(res.json()["method"].as_string(), std::string("GET"));
    PJ_ASSERT_EQ(mock.sent_requests.size(), static_cast<size_t>(1));
}

// ----------------------------------------------------------------------------
// Live Loopback HTTPAdapter Test (TCP + HTTP/1.1 + Keep-Alive Reuse)
// ----------------------------------------------------------------------------
PJ_TEST(HTTPAdapterLiveLoopbackHttp) {
    int srv_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    PJ_ASSERT_TRUE(srv_fd >= 0);

    int opt = 1;
    ::setsockopt(srv_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;  // Ephemeral port

    PJ_ASSERT_EQ(::bind(srv_fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)), 0);
    PJ_ASSERT_EQ(::listen(srv_fd, 4), 0);

    socklen_t alen = sizeof(addr);
    PJ_ASSERT_EQ(::getsockname(srv_fd, reinterpret_cast<struct sockaddr*>(&addr), &alen), 0);
    int port = ::ntohs(addr.sin_port);

    std::thread server_thread([srv_fd]() {
        int client_fd = ::accept(srv_fd, nullptr, nullptr);
        if (client_fd >= 0) {
            char buf[4096];
            // Serve 2 keep-alive requests on the same socket
            for (int i = 0; i < 2; ++i) {
                ssize_t n = ::recv(client_fd, buf, sizeof(buf), 0);
                if (n <= 0) break;
                std::string body = (i == 0) ? "{\"hit\":1}" : "{\"hit\":2}";
                std::ostringstream resp;
                resp << "HTTP/1.1 200 OK\r\n"
                     << "Content-Type: application/json\r\n"
                     << "Content-Length: " << body.size() << "\r\n"
                     << ((i == 1) ? "Connection: close\r\n" : "Connection: keep-alive\r\n")
                     << "\r\n"
                     << body;
                std::string s = resp.str();
                ::send(client_fd, s.data(), s.size(), 0);
            }
            ::close(client_fd);
        }
        ::close(srv_fd);
    });

    pj::HTTPAdapter adapter(4, 4, 0);
    pj::RequestOptions opts;
    opts.timeout_ms = 3000;

    std::ostringstream url_ss;
    url_ss << "http://127.0.0.1:" << port << "/test";

    pj::Request r1;
    r1.method = "GET";
    r1.url = url_ss.str();
    pj::Response res1 = adapter.send(r1.prepare(), opts);
    PJ_ASSERT_EQ(res1.status_code, 200);
    PJ_ASSERT_EQ(res1.json()["hit"].as_int(), 1);

    pj::Request r2;
    r2.method = "GET";
    r2.url = url_ss.str();
    pj::Response res2 = adapter.send(r2.prepare(), opts);
    PJ_ASSERT_EQ(res2.status_code, 200);
    PJ_ASSERT_EQ(res2.json()["hit"].as_int(), 2);

    server_thread.join();
}
