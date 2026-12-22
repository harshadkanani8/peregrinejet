#include <arpa/inet.h>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

namespace {

struct TempCertBundle {
    EVP_PKEY* pkey = nullptr;
    X509* x509 = nullptr;
    std::string ca_path;

    TempCertBundle() : ca_path("/tmp/peregrinejet_test_tls_cert.pem") {
        EVP_PKEY_CTX* pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr);
        if (pctx) {
            EVP_PKEY_keygen_init(pctx);
            EVP_PKEY_CTX_set_rsa_keygen_bits(pctx, 2048);
            EVP_PKEY_keygen(pctx, &pkey);
            EVP_PKEY_CTX_free(pctx);
        }

        x509 = X509_new();
        X509_set_version(x509, 2);
        ASN1_INTEGER_set(X509_get_serialNumber(x509), 1);
        X509_gmtime_adj(X509_get_notBefore(x509), 0);
        X509_gmtime_adj(X509_get_notAfter(x509), 3600);
        X509_set_pubkey(x509, pkey);

        X509_NAME* name = X509_get_subject_name(x509);
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                                   reinterpret_cast<const unsigned char*>("127.0.0.1"), -1, -1, 0);
        X509_set_issuer_name(x509, name);

        X509V3_CTX v3ctx;
        X509V3_set_ctx_nodb(&v3ctx);
        X509V3_set_ctx(&v3ctx, x509, x509, nullptr, nullptr, 0);
        X509_EXTENSION* san = X509V3_EXT_conf_nid(nullptr, &v3ctx, NID_subject_alt_name,
                                                  const_cast<char*>("IP:127.0.0.1,DNS:localhost"));
        if (san) {
            X509_add_ext(x509, san, -1);
            X509_EXTENSION_free(san);
        }

        X509_sign(x509, pkey, EVP_sha256());

        FILE* fp = std::fopen(ca_path.c_str(), "wb");
        if (fp) {
            PEM_write_X509(fp, x509);
            std::fclose(fp);
        }
    }

    ~TempCertBundle() {
        if (x509) X509_free(x509);
        if (pkey) EVP_PKEY_free(pkey);
        std::remove(ca_path.c_str());
    }
};

}  // namespace

// ----------------------------------------------------------------------------
// Live Loopback HTTPS (TLS Verification, Untrusted Reject, & CONNECT Tunnel)
// ----------------------------------------------------------------------------
PJ_TEST(LiveLoopbackHttpsAndConnectTunnel) {
    TempCertBundle cert;
    PJ_ASSERT_TRUE(cert.pkey != nullptr && cert.x509 != nullptr);

    SSL_CTX* srv_ctx = SSL_CTX_new(TLS_server_method());
    PJ_ASSERT_TRUE(srv_ctx != nullptr);
    PJ_ASSERT_EQ(SSL_CTX_use_certificate(srv_ctx, cert.x509), 1);
    PJ_ASSERT_EQ(SSL_CTX_use_PrivateKey(srv_ctx, cert.pkey), 1);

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

    std::string observed_connect_line;
    std::thread srv([srv_fd, srv_ctx, &observed_connect_line]() {
        // 1. Trusted HTTPS request
        {
            int cfd = ::accept(srv_fd, nullptr, nullptr);
            SSL* ssl = SSL_new(srv_ctx);
            SSL_set_fd(ssl, cfd);
            if (SSL_accept(ssl) == 1) {
                char buf[4096];
                SSL_read(ssl, buf, sizeof(buf));
                std::string body = "{\"tls\":true}";
                std::ostringstream resp;
                resp << "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                     << body.size() << "\r\nConnection: close\r\n\r\n" << body;
                std::string s = resp.str();
                SSL_write(ssl, s.data(), static_cast<int>(s.size()));
            }
            SSL_shutdown(ssl);
            SSL_free(ssl);
            ::close(cfd);
        }
        // 2. Untrusted HTTPS request (client rejects self-signed cert)
        {
            int cfd = ::accept(srv_fd, nullptr, nullptr);
            SSL* ssl = SSL_new(srv_ctx);
            SSL_set_fd(ssl, cfd);
            SSL_accept(ssl);  // Expected to fail client verification
            SSL_free(ssl);
            ::close(cfd);
        }
        // 3. HTTPS via HTTP CONNECT tunnel
        {
            int cfd = ::accept(srv_fd, nullptr, nullptr);
            char buf[4096];
            ssize_t n = ::recv(cfd, buf, sizeof(buf), 0);
            if (n > 0) {
                std::string raw(buf, static_cast<size_t>(n));
                size_t crlf = raw.find("\r\n");
                observed_connect_line = raw.substr(0, crlf);
                std::string est = "HTTP/1.1 200 Connection Established\r\n\r\n";
                ::send(cfd, est.data(), est.size(), 0);

                SSL* ssl = SSL_new(srv_ctx);
                SSL_set_fd(ssl, cfd);
                if (SSL_accept(ssl) == 1) {
                    SSL_read(ssl, buf, sizeof(buf));
                    std::string body = "{\"tunneled\":true}";
                    std::ostringstream resp;
                    resp << "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                         << body.size() << "\r\nConnection: close\r\n\r\n" << body;
                    std::string s = resp.str();
                    SSL_write(ssl, s.data(), static_cast<int>(s.size()));
                }
                SSL_shutdown(ssl);
                SSL_free(ssl);
            }
            ::close(cfd);
        }
        ::close(srv_fd);
    });

    std::ostringstream url_ss;
    url_ss << "https://127.0.0.1:" << port << "/secure";

    // 1. Trusted CA bundle succeeds
    pj::RequestOptions ok_opts;
    ok_opts.ca_bundle = cert.ca_path;
    pj::Response r1 = pj::get(url_ss.str(), ok_opts);
    PJ_ASSERT_EQ(r1.status_code, 200);
    PJ_ASSERT_TRUE(r1.json()["tls"].as_bool());

    // 2. Untrusted self-signed cert throws SSLError
    bool threw_ssl = false;
    try {
        pj::get(url_ss.str());
    } catch (const pj::SSLError&) {
        threw_ssl = true;
    }
    PJ_ASSERT_TRUE(threw_ssl);

    // 3. HTTPS CONNECT tunnel succeeds
    std::ostringstream proxy_ss;
    proxy_ss << "http://127.0.0.1:" << port;
    pj::RequestOptions tunnel_opts;
    tunnel_opts.proxies["https"] = proxy_ss.str();
    tunnel_opts.ca_bundle = cert.ca_path;
    pj::Response r3 = pj::get(url_ss.str(), tunnel_opts);
    PJ_ASSERT_EQ(r3.status_code, 200);
    PJ_ASSERT_TRUE(r3.json()["tunneled"].as_bool());

    srv.join();
    SSL_CTX_free(srv_ctx);

    std::ostringstream expected_connect;
    expected_connect << "CONNECT 127.0.0.1:" << port << " HTTP/1.1";
    PJ_ASSERT_EQ(observed_connect_line, expected_connect.str());
}

// ----------------------------------------------------------------------------
// Multi-Threaded Concurrency Test (CookieJar + ConnectionPool)
// ----------------------------------------------------------------------------
PJ_TEST(MultiThreadedCookieJarAndPool) {
    pj::CookieJar jar;
    pj::ConnectionPool pool(4, 4);
    pj::Url u = pj::Url::parse("https://concurrent.example.com/api");

    std::vector<std::thread> workers;
    for (int t = 0; t < 4; ++t) {
        workers.emplace_back([t, &jar, &pool, &u]() {
            for (int i = 0; i < 50; ++i) {
                std::ostringstream cname;
                cname << "c_" << t << "_" << (i % 5);
                jar.set(cname.str(), "val", "concurrent.example.com", "/");
                std::string hdr = jar.cookie_header_for(u);
                (void)hdr;

                pj::PoolKey k;
                k.scheme = "https";
                k.host = "concurrent.example.com";
                k.port = 443;
                auto borrowed = pool.borrow(k);
                (void)borrowed;
            }
        });
    }
    for (auto& w : workers) {
        w.join();
    }
    PJ_ASSERT_EQ(jar.size(), static_cast<size_t>(20));
}
