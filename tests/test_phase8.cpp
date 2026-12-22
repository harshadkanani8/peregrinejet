#include <arpa/inet.h>
#include <cstdint>
#include <cstring>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

namespace {

bool read_exact_fd(int fd, void* dst, size_t n) {
    unsigned char* p = static_cast<unsigned char*>(dst);
    size_t got = 0;
    while (got < n) {
        ssize_t r = ::recv(fd, p + got, n - got, 0);
        if (r <= 0) return false;
        got += static_cast<size_t>(r);
    }
    return true;
}

bool write_all_fd(int fd, const void* src, size_t n) {
    const unsigned char* p = static_cast<const unsigned char*>(src);
    size_t sent = 0;
    while (sent < n) {
        ssize_t w = ::send(fd, p + sent, n - sent, 0);
        if (w <= 0) return false;
        sent += static_cast<size_t>(w);
    }
    return true;
}

std::string read_http_request_line(int fd) {
    std::string buf;
    char ch = 0;
    while (buf.find("\r\n\r\n") == std::string::npos) {
        ssize_t r = ::recv(fd, &ch, 1, 0);
        if (r <= 0) break;
        buf.push_back(ch);
    }
    size_t crlf = buf.find("\r\n");
    return (crlf == std::string::npos) ? buf : buf.substr(0, crlf);
}

int create_loopback_listener(uint16_t& out_port) {
    int lfd = ::socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    ::setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    ::bind(lfd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    ::listen(lfd, 8);
    socklen_t alen = sizeof(addr);
    ::getsockname(lfd, reinterpret_cast<sockaddr*>(&addr), &alen);
    out_port = ntohs(addr.sin_port);
    return lfd;
}

} // namespace

// ----------------------------------------------------------------------------
// Automatic Non-UTF-8 Transcoding (encoding.hpp + Response::text/json)
// ----------------------------------------------------------------------------
PJ_TEST(EncodingTranscodeToUtf8) {
    // ISO-8859-1 -> UTF-8
    PJ_ASSERT_EQ(pj::encoding::to_utf8("Caf\xE9", "iso-8859-1"), std::string("Caf\xC3\xA9"));

    // Windows-1252 (0x80 Euro, 0x93 ldquo, 0x99 TM) -> UTF-8
    PJ_ASSERT_EQ(pj::encoding::to_utf8("\x80\x93\x99", "windows-1252"),
                 std::string("\xE2\x82\xAC\xE2\x80\x9C\xE2\x84\xA2"));

    // UTF-8-SIG strips BOM
    PJ_ASSERT_EQ(pj::encoding::to_utf8("\xEF\xBB\xBFhello", "utf-8-sig"), std::string("hello"));

    // UTF-16LE with BOM + surrogate pair U+1F600 (D83D DE00)
    std::string u16le("\xFF\xFE\x48\x00\x69\x00\x3D\xD8\x00\xDE", 10);
    PJ_ASSERT_EQ(pj::encoding::to_utf8(u16le, "utf-16"), std::string("Hi\xF0\x9F\x98\x80"));

    // UTF-32BE
    std::string u32be("\x00\x00\x00\x41\x00\x00\x00\xE9", 8);
    PJ_ASSERT_EQ(pj::encoding::to_utf8(u32be, "utf-32be"), std::string("A\xC3\xA9"));

    // Response::text() auto-transcodes while keeping Response::body as raw bytes
    pj::Response r;
    r.status_code = 200;
    r.content_consumed = true;
    r.body = "Caf\xE9";
    r.encoding = "ISO-8859-1";
    PJ_ASSERT_EQ(r.text(), std::string("Caf\xC3\xA9"));
    PJ_ASSERT_EQ(r.body, std::string("Caf\xE9"));

    // Response::json() auto-transcodes UTF-16BE JSON via guess_json_utf()
    pj::Response jr;
    jr.status_code = 200;
    jr.content_consumed = true;
    const char raw_json[] = "{\"k\":1}";
    for (size_t i = 0; i < sizeof(raw_json) - 1; ++i) {
        jr.body.push_back('\x00');
        jr.body.push_back(raw_json[i]);
    }
    pj::Json parsed = jr.json();
    PJ_ASSERT_EQ(parsed["k"].as_int(), 1);
}

// ----------------------------------------------------------------------------
// Live SOCKS5 & SOCKS5h Proxy Tunneling (No-Auth, RFC 1929 Auth, Auth Failure)
// ----------------------------------------------------------------------------
PJ_TEST(LiveSocks5ProxyNoAuthAndAuth) {
    uint16_t port = 0;
    int lfd = create_loopback_listener(port);

    std::string req_line_1;
    std::string req_line_2;
    std::string remote_host_2;
    uint16_t remote_port_2 = 0;

    std::thread srv([&]() {
        // Connection 1: SOCKS5 no-auth
        {
            int cfd = ::accept(lfd, nullptr, nullptr);
            unsigned char greet[3] = {0};
            if (read_exact_fd(cfd, greet, 3) && greet[0] == 0x05 && greet[2] == 0x00) {
                const unsigned char sel[2] = {0x05, 0x00};
                write_all_fd(cfd, sel, 2);
                unsigned char hdr[4] = {0};
                if (read_exact_fd(cfd, hdr, 4) && hdr[0] == 0x05 && hdr[1] == 0x01) {
                    unsigned char rest[6] = {0};
                    if (hdr[3] == 0x01) {
                        read_exact_fd(cfd, rest, 6);
                    }
                    const unsigned char rep[10] = {0x05, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0};
                    write_all_fd(cfd, rep, 10);
                    req_line_1 = read_http_request_line(cfd);
                    const char* http_resp =
                        "HTTP/1.1 200 OK\r\nContent-Length: 9\r\nConnection: close\r\n\r\nsocks5-ok";
                    write_all_fd(cfd, http_resp, std::strlen(http_resp));
                }
            }
            ::close(cfd);
        }

        // Connection 2: SOCKS5h with RFC 1929 username/password auth
        {
            int cfd = ::accept(lfd, nullptr, nullptr);
            unsigned char greet[4] = {0};
            if (read_exact_fd(cfd, greet, 4) && greet[0] == 0x05 && greet[1] == 0x02) {
                const unsigned char sel[2] = {0x05, 0x02};
                write_all_fd(cfd, sel, 2);
                unsigned char ahdr[2] = {0};
                read_exact_fd(cfd, ahdr, 2);
                std::vector<char> uname(ahdr[1], 0);
                read_exact_fd(cfd, uname.data(), uname.size());
                unsigned char plen = 0;
                read_exact_fd(cfd, &plen, 1);
                std::vector<char> pass(plen, 0);
                read_exact_fd(cfd, pass.data(), pass.size());
                bool auth_ok = (std::string(uname.begin(), uname.end()) == "alice" &&
                                std::string(pass.begin(), pass.end()) == "s3cr3t");
                const unsigned char arep[2] = {0x01, static_cast<unsigned char>(auth_ok ? 0x00 : 0x01)};
                write_all_fd(cfd, arep, 2);
                if (auth_ok) {
                    unsigned char hdr[4] = {0};
                    read_exact_fd(cfd, hdr, 4);
                    if (hdr[3] == 0x03) {
                        unsigned char dlen = 0;
                        read_exact_fd(cfd, &dlen, 1);
                        std::vector<char> host(dlen, 0);
                        read_exact_fd(cfd, host.data(), dlen);
                        remote_host_2.assign(host.begin(), host.end());
                        unsigned char pbuf[2] = {0};
                        read_exact_fd(cfd, pbuf, 2);
                        remote_port_2 = static_cast<uint16_t>((pbuf[0] << 8) | pbuf[1]);
                    }
                    const unsigned char rep[10] = {0x05, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0};
                    write_all_fd(cfd, rep, 10);
                    req_line_2 = read_http_request_line(cfd);
                    const char* http_resp =
                        "HTTP/1.1 200 OK\r\nContent-Length: 10\r\nConnection: close\r\n\r\nsocks5h-ok";
                    write_all_fd(cfd, http_resp, std::strlen(http_resp));
                }
            }
            ::close(cfd);
        }

        // Connection 3: SOCKS5 auth failure -> ProxyError
        {
            int cfd = ::accept(lfd, nullptr, nullptr);
            unsigned char greet[4] = {0};
            if (read_exact_fd(cfd, greet, 4)) {
                const unsigned char sel[2] = {0x05, 0x02};
                write_all_fd(cfd, sel, 2);
                unsigned char ahdr[2] = {0};
                read_exact_fd(cfd, ahdr, 2);
                std::vector<char> uname(ahdr[1], 0);
                read_exact_fd(cfd, uname.data(), uname.size());
                unsigned char plen = 0;
                read_exact_fd(cfd, &plen, 1);
                std::vector<char> pass(plen, 0);
                read_exact_fd(cfd, pass.data(), pass.size());
                const unsigned char arep[2] = {0x01, 0x01};
                write_all_fd(cfd, arep, 2);
            }
            ::close(cfd);
        }
    });

    pj::Session s;

    // 1. socks5:// no-auth
    {
        std::ostringstream pu;
        pu << "socks5://127.0.0.1:" << port;
        pj::RequestOptions opts;
        opts.proxies["http"] = pu.str();
        pj::Response r = s.get("http://127.0.0.1:8080/socks5-ok", opts);
        PJ_ASSERT_EQ(r.status_code, 200);
        PJ_ASSERT_EQ(r.text(), std::string("socks5-ok"));
    }

    // 2. socks5h:// with auth & remote DNS
    {
        std::ostringstream pu;
        pu << "socks5h://alice:s3cr3t@127.0.0.1:" << port;
        pj::RequestOptions opts;
        opts.proxies["http"] = pu.str();
        pj::Response r = s.get("http://api.remote.test:8080/remote", opts);
        PJ_ASSERT_EQ(r.status_code, 200);
        PJ_ASSERT_EQ(r.text(), std::string("socks5h-ok"));
    }

    // 3. socks5:// bad credentials -> ProxyError
    {
        std::ostringstream pu;
        pu << "socks5h://alice:wrong@127.0.0.1:" << port;
        pj::RequestOptions opts;
        opts.proxies["http"] = pu.str();
        bool caught = false;
        try {
            s.get("http://api.remote.test/fail", opts);
        } catch (const pj::ProxyError&) {
            caught = true;
        }
        PJ_ASSERT_TRUE(caught);
    }

    srv.join();
    ::close(lfd);

    PJ_ASSERT_EQ(req_line_1, std::string("GET /socks5-ok HTTP/1.1"));
    PJ_ASSERT_EQ(req_line_2, std::string("GET /remote HTTP/1.1"));
    PJ_ASSERT_EQ(remote_host_2, std::string("api.remote.test"));
    PJ_ASSERT_EQ(remote_port_2, static_cast<uint16_t>(8080));
}

// ----------------------------------------------------------------------------
// Live SOCKS4a Proxy Tunneling
// ----------------------------------------------------------------------------
PJ_TEST(LiveSocks4aProxyTunnel) {
    uint16_t port = 0;
    int lfd = create_loopback_listener(port);

    std::string req_line;
    std::string observed_user;
    std::string observed_host;
    uint16_t observed_port = 0;

    std::thread srv([&]() {
        int cfd = ::accept(lfd, nullptr, nullptr);
        unsigned char hdr[8] = {0};
        if (read_exact_fd(cfd, hdr, 8) && hdr[0] == 0x04 && hdr[1] == 0x01) {
            observed_port = static_cast<uint16_t>((hdr[2] << 8) | hdr[3]);
            auto read_cstr = [&](std::string& out) {
                char c = 0;
                while (::recv(cfd, &c, 1, 0) == 1 && c != '\0') {
                    out.push_back(c);
                }
            };
            read_cstr(observed_user);
            if (hdr[4] == 0 && hdr[5] == 0 && hdr[6] == 0 && hdr[7] != 0) {
                read_cstr(observed_host);
            }
            const unsigned char rep[8] = {0x00, 0x5A, 0, 0, 0, 0, 0, 0};
            write_all_fd(cfd, rep, 8);
            req_line = read_http_request_line(cfd);
            const char* http_resp =
                "HTTP/1.1 200 OK\r\nContent-Length: 10\r\nConnection: close\r\n\r\nsocks4a-ok";
            write_all_fd(cfd, http_resp, std::strlen(http_resp));
        }
        ::close(cfd);
    });

    std::ostringstream pu;
    pu << "socks4a://bob@127.0.0.1:" << port;
    pj::RequestOptions opts;
    opts.proxies["http"] = pu.str();
    pj::Response r = pj::get("http://remote.example:9000/hello", opts);

    srv.join();
    ::close(lfd);

    PJ_ASSERT_EQ(r.status_code, 200);
    PJ_ASSERT_EQ(r.text(), std::string("socks4a-ok"));
    PJ_ASSERT_EQ(observed_user, std::string("bob"));
    PJ_ASSERT_EQ(observed_host, std::string("remote.example"));
    PJ_ASSERT_EQ(observed_port, static_cast<uint16_t>(9000));
    PJ_ASSERT_EQ(req_line, std::string("GET /hello HTTP/1.1"));
}
