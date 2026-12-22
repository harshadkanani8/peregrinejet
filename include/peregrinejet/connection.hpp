/*
 * =========================================================================
 *     ____                              _             __     __ 
 *    / __ \___  ________  ____ ______(_)___  ___     / /__  / /_
 *   / /_/ / _ \/ ___/ _ \/ __ `/ ___/ / __ \/ _ \   / / _ \/ __/
 *  / ____/  __/ /  /  __/ /_/ / /  / / / / /  __/  / /  __/ /_  
 * /_/    \___/_/   \___/\__, /_/  /_/_/ /_/\___/__/ /\___/\__/  
 *                      /____/                 /___/             
 *
 *  PeregrineJet -- Modern C++ HTTP Client Library
 *  Author: Harshad M. Kanani
 *  Copyright (c) 2026 Harshad Kanani. All rights reserved.
 *  SPDX-License-Identifier: Apache-2.0
 * =========================================================================
 */

// ============================================================================
// peregrinejet/connection.hpp
//
// ByteStream interface and cross-platform POSIX/Winsock2 + OpenSSL TLS connection.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <cerrno>
#include <cstring>
#include <memory>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <sstream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include "exceptions.hpp"

namespace peregrinejet {

namespace detail {
#ifdef _WIN32
using socket_t = SOCKET;
static const socket_t kInvalidSocket = INVALID_SOCKET;
inline void close_socket_fd(socket_t fd) { ::closesocket(fd); }
inline int last_socket_error() { return ::WSAGetLastError(); }
inline void ensure_wsa_init() {
    struct WsaGuard {
        WsaGuard() { WSADATA w; ::WSAStartup(MAKEWORD(2, 2), &w); }
        ~WsaGuard() { ::WSACleanup(); }
    };
    static WsaGuard guard;
}
#else
using socket_t = int;
static const socket_t kInvalidSocket = -1;
inline void close_socket_fd(socket_t fd) { ::close(fd); }
inline int last_socket_error() { return errno; }
inline void ensure_wsa_init() {}
#endif
}  // namespace detail

// ============================================================================
// Abstract ByteStream Interface (enables MockStream / custom transports)
// ============================================================================
class ByteStream {
public:
    virtual ~ByteStream() = default;
    // Returns >0 bytes read, 0 on clean EOF; throws ReadTimeout / ConnectionError / SSLError
    virtual size_t read(char* buf, size_t len, int timeout_ms) = 0;
    virtual void write_all(const char* buf, size_t len) = 0;
    virtual bool is_alive() const = 0;
    virtual void close() = 0;
};

// ============================================================================
// Cross-Platform Socket (POSIX / Winsock2) + OpenSSL Client TLS Connection
// ============================================================================
class TcpTlsConnection : public ByteStream {
public:
    TcpTlsConnection(detail::socket_t fd, SSL_CTX* ctx, SSL* ssl)
        : fd_(fd), ctx_(ctx), ssl_(ssl) {}

    ~TcpTlsConnection() override {
        close();
    }

    TcpTlsConnection(const TcpTlsConnection&) = delete;
    TcpTlsConnection& operator=(const TcpTlsConnection&) = delete;

    static std::shared_ptr<TcpTlsConnection> connect(
        const std::string& host,
        int port,
        bool use_tls,
        bool verify_ssl,
        const std::string& ca_bundle,
        const std::string& client_cert,
        const std::string& client_key,
        int connect_timeout_ms,
        const std::string& url_for_error = "") {
        detail::ensure_wsa_init();

        std::ostringstream port_ss;
        port_ss << port;
        std::string port_str = port_ss.str();

        struct addrinfo hints;
        std::memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        struct addrinfo* res = nullptr;
        int gai_err = ::getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
        if (gai_err != 0 || !res) {
            throw ConnectionError(
                std::string("Failed to resolve host '") + host + "': " + ::gai_strerror(gai_err),
                0, url_for_error);
        }

        detail::socket_t fd = detail::kInvalidSocket;
        bool timed_out = false;
        int last_err = 0;

        for (struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
            fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
            if (fd == detail::kInvalidSocket) {
                last_err = detail::last_socket_error();
                continue;
            }

            if (!set_nonblocking(fd, true)) {
                last_err = detail::last_socket_error();
                detail::close_socket_fd(fd);
                fd = detail::kInvalidSocket;
                continue;
            }

            int rc = ::connect(fd, p->ai_addr, static_cast<int>(p->ai_addrlen));
            if (rc == 0) {
                break;
            }
            int err = detail::last_socket_error();
#ifdef _WIN32
            bool in_progress = (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
            bool in_progress = (err == EINPROGRESS);
#endif
            if (!in_progress) {
                last_err = err;
                detail::close_socket_fd(fd);
                fd = detail::kInvalidSocket;
                continue;
            }

            int pr = poll_socket(fd, POLLOUT, connect_timeout_ms);
            if (pr == 0) {
                timed_out = true;
                detail::close_socket_fd(fd);
                fd = detail::kInvalidSocket;
                continue;
            }
            if (pr < 0) {
                last_err = detail::last_socket_error();
                detail::close_socket_fd(fd);
                fd = detail::kInvalidSocket;
                continue;
            }

            int so_err = 0;
            socklen_t so_len = sizeof(so_err);
            if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &so_len) < 0 ||
                so_err != 0) {
                last_err = (so_err != 0) ? so_err : detail::last_socket_error();
                detail::close_socket_fd(fd);
                fd = detail::kInvalidSocket;
                continue;
            }
            break;
        }
        ::freeaddrinfo(res);

        if (fd == detail::kInvalidSocket) {
            if (timed_out) {
                throw ConnectTimeout("Connection timed out to " + host + ":" + port_str, 0, url_for_error);
            }
            throw ConnectionError(
                "Failed to connect to " + host + ":" + port_str + ": " + std::strerror(last_err),
                0, url_for_error);
        }

        auto conn = std::make_shared<TcpTlsConnection>(fd, nullptr, nullptr);
        if (!use_tls) {
            set_nonblocking(fd, false);
            return conn;
        }

        conn->upgrade_to_tls(host, verify_ssl, ca_bundle, client_cert, client_key, connect_timeout_ms, url_for_error);
        return conn;
    }

    // Upgrades an existing plain TCP socket to TLS (used for HTTPS and HTTP CONNECT proxy tunnels)
    void upgrade_to_tls(const std::string& host,
                        bool verify_ssl,
                        const std::string& ca_bundle,
                        const std::string& client_cert,
                        const std::string& client_key,
                        int timeout_ms,
                        const std::string& url_for_error = "") {
        if (ssl_) return;
        set_nonblocking(fd_, true);

        SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
        if (!ctx) {
            throw SSLError("Failed to create OpenSSL SSL_CTX", 0, url_for_error);
        }

        SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);

        if (verify_ssl) {
            SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
            if (!ca_bundle.empty()) {
                if (SSL_CTX_load_verify_locations(ctx, ca_bundle.c_str(), nullptr) != 1) {
                    SSL_CTX_free(ctx);
                    throw SSLError("Failed to load CA bundle: " + ca_bundle, 0, url_for_error);
                }
            } else {
                SSL_CTX_set_default_verify_paths(ctx);
            }
        } else {
            SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, nullptr);
        }

        if (!client_cert.empty()) {
            if (SSL_CTX_use_certificate_chain_file(ctx, client_cert.c_str()) != 1) {
                SSL_CTX_free(ctx);
                throw SSLError("Failed to load client certificate: " + client_cert, 0, url_for_error);
            }
            const char* key_path = client_key.empty() ? client_cert.c_str() : client_key.c_str();
            if (SSL_CTX_use_PrivateKey_file(ctx, key_path, SSL_FILETYPE_PEM) != 1) {
                SSL_CTX_free(ctx);
                throw SSLError("Failed to load client private key", 0, url_for_error);
            }
        }

        SSL* ssl = SSL_new(ctx);
        if (!ssl) {
            SSL_CTX_free(ctx);
            throw SSLError("Failed to create OpenSSL SSL handle", 0, url_for_error);
        }

        SSL_set_tlsext_host_name(ssl, host.c_str());
        if (verify_ssl) {
            struct in_addr ipv4;
            struct in6_addr ipv6;
            if (::inet_pton(AF_INET, host.c_str(), &ipv4) == 1 ||
                ::inet_pton(AF_INET6, host.c_str(), &ipv6) == 1) {
                X509_VERIFY_PARAM* param = SSL_get0_param(ssl);
                X509_VERIFY_PARAM_set1_ip_asc(param, host.c_str());
            } else {
                SSL_set1_host(ssl, host.c_str());
            }
        }

        SSL_set_fd(ssl, static_cast<int>(fd_));

        while (true) {
            int ret = SSL_connect(ssl);
            if (ret == 1) break;
            int err = SSL_get_error(ssl, ret);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
                int pr = poll_socket(fd_, (err == SSL_ERROR_WANT_READ) ? POLLIN : POLLOUT, timeout_ms);
                if (pr == 0) {
                    SSL_free(ssl);
                    SSL_CTX_free(ctx);
                    throw ConnectTimeout("TLS handshake timed out with " + host, 0, url_for_error);
                }
                if (pr > 0) continue;
            }
            std::string ssl_msg = last_openssl_error();
            SSL_free(ssl);
            SSL_CTX_free(ctx);
            throw SSLError("TLS handshake failed with " + host + ": " + ssl_msg, 0, url_for_error);
        }

        ctx_ = ctx;
        ssl_ = ssl;
    }

    size_t read(char* buf, size_t len, int timeout_ms) override {
        if (fd_ == detail::kInvalidSocket) throw ConnectionError("Read on closed connection");

        if (ssl_) {
            while (true) {
                int ret = SSL_read(ssl_, buf, static_cast<int>(len));
                if (ret > 0) return static_cast<size_t>(ret);
                int err = SSL_get_error(ssl_, ret);
                if (err == SSL_ERROR_ZERO_RETURN) return 0;
                if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
                    wait_fd((err == SSL_ERROR_WANT_READ) ? POLLIN : POLLOUT, timeout_ms);
                    continue;
                }
                throw SSLError("SSL_read failed: " + last_openssl_error());
            }
        }

        wait_fd(POLLIN, timeout_ms);
        while (true) {
            ssize_t ret = ::recv(fd_, buf, static_cast<int>(len), 0);
            if (ret > 0) return static_cast<size_t>(ret);
            if (ret == 0) return 0;
            int err = detail::last_socket_error();
#ifndef _WIN32
            if (err == EINTR) continue;
            if (err == EAGAIN || err == EWOULDBLOCK) {
#else
            if (err == WSAEWOULDBLOCK) {
#endif
                wait_fd(POLLIN, timeout_ms);
                continue;
            }
            throw ConnectionError(std::string("Socket recv failed: ") + std::strerror(err));
        }
    }

    void write_all(const char* buf, size_t len) override {
        if (fd_ == detail::kInvalidSocket) throw ConnectionError("Write on closed connection");
        size_t sent = 0;
        while (sent < len) {
            if (ssl_) {
                int ret = SSL_write(ssl_, buf + sent, static_cast<int>(len - sent));
                if (ret > 0) {
                    sent += static_cast<size_t>(ret);
                    continue;
                }
                int err = SSL_get_error(ssl_, ret);
                if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
                    wait_fd((err == SSL_ERROR_WANT_READ) ? POLLIN : POLLOUT, 10000);
                    continue;
                }
                throw SSLError("SSL_write failed: " + last_openssl_error());
            }

#ifdef MSG_NOSIGNAL
            ssize_t ret = ::send(fd_, buf + sent, static_cast<int>(len - sent), MSG_NOSIGNAL);
#else
            ssize_t ret = ::send(fd_, buf + sent, static_cast<int>(len - sent), 0);
#endif
            if (ret > 0) {
                sent += static_cast<size_t>(ret);
                continue;
            }
            int err = detail::last_socket_error();
#ifndef _WIN32
            if (ret < 0 && err == EINTR) continue;
            if (ret < 0 && (err == EAGAIN || err == EWOULDBLOCK)) {
#else
            if (ret < 0 && err == WSAEWOULDBLOCK) {
#endif
                wait_fd(POLLOUT, 10000);
                continue;
            }
            throw ConnectionError(std::string("Socket send failed: ") + std::strerror(err));
        }
    }

    bool is_alive() const override {
        if (fd_ == detail::kInvalidSocket) return false;
        struct pollfd pfd;
        pfd.fd = fd_;
        pfd.events = POLLIN;
        pfd.revents = 0;
#ifdef _WIN32
        int pr = ::WSAPoll(&pfd, 1, 0);
#else
        int pr = ::poll(&pfd, 1, 0);
#endif
        if (pr < 0) return false;
        if (pr == 0) return true;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return false;
        if (pfd.revents & POLLIN) {
            char probe;
            ssize_t r = ::recv(fd_, &probe, 1, MSG_PEEK);
            if (r <= 0) return false;
        }
        return true;
    }

    void close() override {
        if (ssl_) {
            SSL_shutdown(ssl_);
            SSL_free(ssl_);
            ssl_ = nullptr;
        }
        if (ctx_) {
            SSL_CTX_free(ctx_);
            ctx_ = nullptr;
        }
        if (fd_ != detail::kInvalidSocket) {
            detail::close_socket_fd(fd_);
            fd_ = detail::kInvalidSocket;
        }
    }

private:
    detail::socket_t fd_ = detail::kInvalidSocket;
    SSL_CTX* ctx_ = nullptr;
    SSL* ssl_ = nullptr;

    static bool set_nonblocking(detail::socket_t fd, bool nonblocking) {
#ifdef _WIN32
        u_long mode = nonblocking ? 1 : 0;
        return ::ioctlsocket(fd, FIONBIO, &mode) == 0;
#else
        int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags < 0) return false;
        if (nonblocking) flags |= O_NONBLOCK;
        else flags &= ~O_NONBLOCK;
        return ::fcntl(fd, F_SETFL, flags) == 0;
#endif
    }

    static int poll_socket(detail::socket_t fd, short events, int timeout_ms) {
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = events;
        pfd.revents = 0;
        int wait_ms = (timeout_ms > 0) ? timeout_ms : -1;
        while (true) {
#ifdef _WIN32
            int pr = ::WSAPoll(&pfd, 1, wait_ms);
#else
            int pr = ::poll(&pfd, 1, wait_ms);
            if (pr < 0 && errno == EINTR) continue;
#endif
            return pr;
        }
    }

    void wait_fd(short events, int timeout_ms) {
        int pr = poll_socket(fd_, events, timeout_ms);
        if (pr > 0) return;
        if (pr == 0) {
            throw ReadTimeout("Socket read/write timed out");
        }
        throw ConnectionError("poll() failed");
    }

    static std::string last_openssl_error() {
        unsigned long err = ERR_get_error();
        if (err == 0) return "unknown TLS error";
        char buf[256];
        ERR_error_string_n(err, buf, sizeof(buf));
        return std::string(buf);
    }
};

}  // namespace peregrinejet
