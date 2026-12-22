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
// peregrinejet/adapter.hpp
//
// Transport adapter interface, pooled streaming source, and HTTP/proxy adapter.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#endif

#include "common.hpp"
#include "compression.hpp"
#include "connection.hpp"
#include "env.hpp"
#include "exceptions.hpp"
#include "pool.hpp"
#include "request.hpp"
#include "response.hpp"
#include "url.hpp"
#include "wire.hpp"

namespace peregrinejet {

// ============================================================================
// Base Transport Adapter
// ============================================================================
class BaseAdapter {
public:
    virtual ~BaseAdapter() = default;
    virtual Response send(const PreparedRequest& req, const RequestOptions& opts) = 0;
    virtual void close() = 0;
};

// ============================================================================
// StreamSource backed by HttpResponseParser + ByteStream + ConnectionPool
// Decodes Content-Length and Transfer-Encoding: chunked incrementally, and
// returns keep-alive sockets back to ConnectionPool upon clean completion.
// ============================================================================
class PooledStreamSource : public StreamSource {
public:
    PooledStreamSource(std::shared_ptr<ByteStream> conn,
                       ConnectionPool* pool,
                       PoolKey key,
                       wire::HttpResponseParser parser,
                       int read_timeout_ms)
        : conn_(std::move(conn)),
          pool_(pool),
          key_(std::move(key)),
          parser_(std::move(parser)),
          read_timeout_ms_(read_timeout_ms) {
        pending_ = parser_.take_decoded_body();
        if (parser_.is_done()) {
            release_connection();
        }
    }

    ~PooledStreamSource() override {
        close();
    }

    size_t read_chunk(char* buf, size_t max_len) override {
        while (pending_.empty()) {
            if (parser_.is_done() || !conn_) {
                release_connection();
                return 0;
            }
            char tmp[8192];
            size_t n = conn_->read(tmp, sizeof(tmp), read_timeout_ms_);
            if (n == 0) {
                parser_.finish_eof();
                pending_ = parser_.take_decoded_body();
                if (pending_.empty()) {
                    release_connection();
                    return 0;
                }
                break;
            }
            parser_.feed(tmp, n);
            pending_ = parser_.take_decoded_body();
            if (parser_.is_done()) {
                release_connection();
                if (pending_.empty()) return 0;
            }
        }

        size_t take = std::min(max_len, pending_.size());
        std::memcpy(buf, pending_.data(), take);
        pending_.erase(0, take);
        return take;
    }

    void close() override {
        if (conn_) {
            if (parser_.is_done() && !parser_.should_close_connection() && pool_) {
                pool_->put(key_, conn_);
            } else {
                conn_->close();
            }
            conn_.reset();
        }
    }

private:
    std::shared_ptr<ByteStream> conn_;
    ConnectionPool* pool_;
    PoolKey key_;
    wire::HttpResponseParser parser_;
    int read_timeout_ms_;
    std::string pending_;

    void release_connection() {
        if (!conn_) return;
        if (!parser_.should_close_connection() && pool_) {
            pool_->put(key_, conn_);
        } else {
            conn_->close();
        }
        conn_.reset();
    }
};

// ============================================================================
// HTTPAdapter
// ============================================================================
class HTTPAdapter : public BaseAdapter {
public:
    explicit HTTPAdapter(size_t pool_connections = 10,
                         size_t pool_maxsize = 10,
                         int max_retries = 0)
        : pool_(pool_connections, pool_maxsize), max_retries_(max_retries) {}

    Response send(const PreparedRequest& req, const RequestOptions& opts) override {
        int connect_timeout = (opts.connect_timeout_ms >= 0) ? opts.connect_timeout_ms : opts.timeout_ms;
        int read_timeout = (opts.read_timeout_ms >= 0) ? opts.read_timeout_ms : opts.timeout_ms;

        bool use_tls = (req.parsed_url.scheme == "https");
        if (!use_tls && req.parsed_url.scheme != "http") {
            throw InvalidSchema("Unsupported URL scheme: " + req.parsed_url.scheme, 0, req.url);
        }

        std::string proxy_str = env::select_proxy(req.parsed_url, opts.proxies);
        Url proxy_url;
        bool has_proxy = false;
        if (!proxy_str.empty()) {
            if (proxy_str.find("://") == std::string::npos) {
                proxy_str = "http://" + proxy_str;
            }
            try {
                proxy_url = Url::parse(proxy_str);
            } catch (const InvalidURL& e) {
                throw InvalidProxyURL(e.what(), 0, proxy_str);
            }
            has_proxy = true;
        }

        PoolKey key;
        key.scheme = req.parsed_url.scheme;
        key.host = has_proxy ? ("proxy:" + proxy_url.host_port() + "->" + req.parsed_url.host) : req.parsed_url.host;
        key.port = has_proxy ? req.parsed_url.effective_port() : req.parsed_url.effective_port();
        key.verify_ssl = opts.verify_ssl;
        key.ca_bundle = opts.ca_bundle;
        key.client_cert = opts.client_cert;
        key.client_key = opts.client_key;

        int attempts = 0;
        while (true) {
            try {
                return send_once(req, opts, key, use_tls, has_proxy, proxy_url, connect_timeout, read_timeout);
            } catch (const SSLError&) {
                throw;
            } catch (const ConnectTimeout&) {
                if (attempts++ >= max_retries_) throw;
            } catch (const ConnectionError&) {
                if (attempts++ >= max_retries_) throw;
            }
        }
    }

    void close() override {
        pool_.clear();
    }

private:
    ConnectionPool pool_;
    int max_retries_;

    static bool is_socks_scheme(const std::string& scheme) {
        return scheme == "socks4" || scheme == "socks4a" ||
               scheme == "socks5" || scheme == "socks5h";
    }

    static void read_exact_from_conn(const std::shared_ptr<TcpTlsConnection>& conn,
                                     unsigned char* dst,
                                     size_t n,
                                     int read_timeout,
                                     const std::string& req_url) {
        size_t got = 0;
        while (got < n) {
            size_t r = conn->read(reinterpret_cast<char*>(dst + got), n - got, read_timeout);
            if (r == 0) {
                throw ProxyError("Proxy closed connection during SOCKS handshake", 0, req_url);
            }
            got += r;
        }
    }

    static bool resolve_first_ip(const std::string& host,
                                 int family,
                                 unsigned char* out_addr,
                                 size_t out_len) {
        struct addrinfo hints;
        std::memset(&hints, 0, sizeof(hints));
        hints.ai_family = family;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo* res = nullptr;
        if (::getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) {
            return false;
        }
        bool ok = false;
        if (res->ai_family == AF_INET && out_len >= 4) {
            const struct sockaddr_in* sa = reinterpret_cast<const struct sockaddr_in*>(res->ai_addr);
            std::memcpy(out_addr, &sa->sin_addr, 4);
            ok = true;
        } else if (res->ai_family == AF_INET6 && out_len >= 16) {
            const struct sockaddr_in6* sa6 = reinterpret_cast<const struct sockaddr_in6*>(res->ai_addr);
            std::memcpy(out_addr, &sa6->sin6_addr, 16);
            ok = true;
        }
        ::freeaddrinfo(res);
        return ok;
    }

    static void establish_socks4_tunnel(const std::shared_ptr<TcpTlsConnection>& conn,
                                        const PreparedRequest& req,
                                        const Url& proxy_url,
                                        int read_timeout) {
        uint16_t port = static_cast<uint16_t>(req.parsed_url.effective_port());
        unsigned char ip4[4] = {0, 0, 0, 0};
        struct in_addr addr4;
        bool is_ipv4 = (::inet_pton(AF_INET, req.parsed_url.host.c_str(), &addr4) == 1);
        bool use_socks4a = false;

        if (is_ipv4) {
            std::memcpy(ip4, &addr4, 4);
        } else if (proxy_url.scheme == "socks4a") {
            ip4[3] = 1; // 0.0.0.1 signals SOCKS4a domain name
            use_socks4a = true;
        } else {
            if (!resolve_first_ip(req.parsed_url.host, AF_INET, ip4, 4)) {
                throw ProxyError("SOCKS4 failed to resolve IPv4 for host: " + req.parsed_url.host,
                                 0, req.url);
            }
        }

        std::vector<unsigned char> pkt;
        pkt.reserve(16 + proxy_url.username.size() + req.parsed_url.host.size());
        pkt.push_back(0x04); // VN
        pkt.push_back(0x01); // CD = CONNECT
        pkt.push_back(static_cast<unsigned char>((port >> 8) & 0xFF));
        pkt.push_back(static_cast<unsigned char>(port & 0xFF));
        pkt.insert(pkt.end(), ip4, ip4 + 4);
        for (size_t i = 0; i < proxy_url.username.size(); ++i) {
            pkt.push_back(static_cast<unsigned char>(proxy_url.username[i]));
        }
        pkt.push_back(0x00);
        if (use_socks4a) {
            for (size_t i = 0; i < req.parsed_url.host.size(); ++i) {
                pkt.push_back(static_cast<unsigned char>(req.parsed_url.host[i]));
            }
            pkt.push_back(0x00);
        }

        conn->write_all(reinterpret_cast<const char*>(pkt.data()), pkt.size());

        unsigned char rep[8];
        read_exact_from_conn(conn, rep, 8, read_timeout, req.url);
        if (rep[1] != 0x5A) {
            throw ProxyError("SOCKS4 CONNECT tunnel failed", static_cast<int>(rep[1]), req.url);
        }
    }

    static void establish_socks5_tunnel(const std::shared_ptr<TcpTlsConnection>& conn,
                                        const PreparedRequest& req,
                                        const Url& proxy_url,
                                        int read_timeout) {
        bool has_auth = proxy_url.has_auth();
        if (has_auth) {
            if (proxy_url.username.size() > 255 || proxy_url.password.size() > 255) {
                throw ProxyError("SOCKS5 username/password exceeds 255 bytes", 0, req.url);
            }
            const unsigned char greet[4] = {0x05, 0x02, 0x00, 0x02};
            conn->write_all(reinterpret_cast<const char*>(greet), 4);
        } else {
            const unsigned char greet[3] = {0x05, 0x01, 0x00};
            conn->write_all(reinterpret_cast<const char*>(greet), 3);
        }

        unsigned char sel[2];
        read_exact_from_conn(conn, sel, 2, read_timeout, req.url);
        if (sel[0] != 0x05) {
            throw ProxyError("Invalid SOCKS5 version in greeting reply", static_cast<int>(sel[0]), req.url);
        }
        if (sel[1] == 0xFF) {
            throw ProxyError("SOCKS5 proxy rejected authentication methods", 0, req.url);
        }
        if (sel[1] == 0x02) {
            if (!has_auth) {
                throw ProxyError("SOCKS5 proxy requires username/password authentication", 0, req.url);
            }
            std::vector<unsigned char> auth_pkt;
            auth_pkt.reserve(3 + proxy_url.username.size() + proxy_url.password.size());
            auth_pkt.push_back(0x01); // RFC 1929 subnegotiation version
            auth_pkt.push_back(static_cast<unsigned char>(proxy_url.username.size()));
            for (size_t i = 0; i < proxy_url.username.size(); ++i) {
                auth_pkt.push_back(static_cast<unsigned char>(proxy_url.username[i]));
            }
            auth_pkt.push_back(static_cast<unsigned char>(proxy_url.password.size()));
            for (size_t i = 0; i < proxy_url.password.size(); ++i) {
                auth_pkt.push_back(static_cast<unsigned char>(proxy_url.password[i]));
            }
            conn->write_all(reinterpret_cast<const char*>(auth_pkt.data()), auth_pkt.size());

            unsigned char auth_rep[2];
            read_exact_from_conn(conn, auth_rep, 2, read_timeout, req.url);
            if (auth_rep[1] != 0x00) {
                throw ProxyError("SOCKS5 authentication failed", static_cast<int>(auth_rep[1]), req.url);
            }
        } else if (sel[1] != 0x00) {
            throw ProxyError("SOCKS5 proxy selected unsupported auth method",
                             static_cast<int>(sel[1]), req.url);
        }

        uint16_t port = static_cast<uint16_t>(req.parsed_url.effective_port());
        std::vector<unsigned char> creq;
        creq.reserve(10 + req.parsed_url.host.size());
        creq.push_back(0x05); // VER
        creq.push_back(0x01); // CMD = CONNECT
        creq.push_back(0x00); // RSV

        struct in_addr addr4;
        struct in6_addr addr6;
        unsigned char resolved[16];
        if (::inet_pton(AF_INET, req.parsed_url.host.c_str(), &addr4) == 1) {
            creq.push_back(0x01); // IPv4
            const unsigned char* p = reinterpret_cast<const unsigned char*>(&addr4);
            creq.insert(creq.end(), p, p + 4);
        } else if (::inet_pton(AF_INET6, req.parsed_url.host.c_str(), &addr6) == 1) {
            creq.push_back(0x04); // IPv6
            const unsigned char* p = reinterpret_cast<const unsigned char*>(&addr6);
            creq.insert(creq.end(), p, p + 16);
        } else if (proxy_url.scheme == "socks5" &&
                   resolve_first_ip(req.parsed_url.host, AF_INET, resolved, 4)) {
            creq.push_back(0x01);
            creq.insert(creq.end(), resolved, resolved + 4);
        } else {
            if (req.parsed_url.host.size() > 255) {
                throw ProxyError("Target hostname exceeds 255 bytes for SOCKS5", 0, req.url);
            }
            creq.push_back(0x03); // DOMAINNAME
            creq.push_back(static_cast<unsigned char>(req.parsed_url.host.size()));
            for (size_t i = 0; i < req.parsed_url.host.size(); ++i) {
                creq.push_back(static_cast<unsigned char>(req.parsed_url.host[i]));
            }
        }
        creq.push_back(static_cast<unsigned char>((port >> 8) & 0xFF));
        creq.push_back(static_cast<unsigned char>(port & 0xFF));

        conn->write_all(reinterpret_cast<const char*>(creq.data()), creq.size());

        unsigned char head[4];
        read_exact_from_conn(conn, head, 4, read_timeout, req.url);
        if (head[0] != 0x05) {
            throw ProxyError("Invalid SOCKS5 version in CONNECT reply", static_cast<int>(head[0]), req.url);
        }
        if (head[1] != 0x00) {
            throw ProxyError("SOCKS5 CONNECT tunnel failed", static_cast<int>(head[1]), req.url);
        }

        unsigned char drain[260];
        if (head[3] == 0x01) {
            read_exact_from_conn(conn, drain, 6, read_timeout, req.url);
        } else if (head[3] == 0x04) {
            read_exact_from_conn(conn, drain, 18, read_timeout, req.url);
        } else if (head[3] == 0x03) {
            unsigned char dlen = 0;
            read_exact_from_conn(conn, &dlen, 1, read_timeout, req.url);
            read_exact_from_conn(conn, drain, static_cast<size_t>(dlen) + 2, read_timeout, req.url);
        } else {
            throw ProxyError("SOCKS5 invalid ATYP in CONNECT reply", static_cast<int>(head[3]), req.url);
        }
    }

    static void establish_connect_tunnel(const std::shared_ptr<TcpTlsConnection>& conn,
                                         const PreparedRequest& req,
                                         const Url& proxy_url,
                                         int read_timeout) {
        std::ostringstream target;
        target << req.parsed_url.host << ":" << req.parsed_url.effective_port();
        std::ostringstream creq;
        creq << "CONNECT " << target.str() << " HTTP/1.1\r\n"
             << "Host: " << target.str() << "\r\n";
        if (proxy_url.has_auth()) {
            creq << "Proxy-Authorization: Basic "
                 << detail::base64_encode(proxy_url.username + ":" + proxy_url.password) << "\r\n";
        }
        creq << "\r\n";
        std::string raw = creq.str();
        conn->write_all(raw.data(), raw.size());

        // Read CONNECT response head (HEAD mode ignores any Content-Length)
        wire::HttpResponseParser cparser("HEAD");
        char buf[2048];
        while (!cparser.headers_complete()) {
            size_t n = conn->read(buf, sizeof(buf), read_timeout);
            if (n == 0) throw ProxyError("Proxy closed connection during CONNECT", 0, req.url);
            cparser.feed(buf, n);
        }
        if (cparser.status_code() < 200 || cparser.status_code() >= 300) {
            throw ProxyError("Proxy CONNECT tunnel failed", cparser.status_code(), req.url);
        }
    }

    Response send_once(const PreparedRequest& req,
                       const RequestOptions& opts,
                       const PoolKey& key,
                       bool use_tls,
                       bool has_proxy,
                       const Url& proxy_url,
                       int connect_timeout,
                       int read_timeout) {
        bool is_socks = has_proxy && is_socks_scheme(proxy_url.scheme);
        std::shared_ptr<ByteStream> conn = pool_.borrow(key);
        if (!conn) {
            if (has_proxy) {
                int pport = (proxy_url.port > 0) ? proxy_url.port : (is_socks ? 1080 : 8080);
                bool proxy_tls = (!is_socks && proxy_url.scheme == "https");
                auto tcp = TcpTlsConnection::connect(
                    proxy_url.host, pport, proxy_tls, opts.verify_ssl, opts.ca_bundle,
                    opts.client_cert, opts.client_key, connect_timeout, req.url);
                if (is_socks) {
                    if (proxy_url.scheme == "socks4" || proxy_url.scheme == "socks4a") {
                        establish_socks4_tunnel(tcp, req, proxy_url, read_timeout);
                    } else {
                        establish_socks5_tunnel(tcp, req, proxy_url, read_timeout);
                    }
                    if (use_tls) {
                        tcp->upgrade_to_tls(req.parsed_url.host, opts.verify_ssl, opts.ca_bundle,
                                            opts.client_cert, opts.client_key, connect_timeout, req.url);
                    }
                } else if (use_tls) {
                    establish_connect_tunnel(tcp, req, proxy_url, read_timeout);
                    tcp->upgrade_to_tls(req.parsed_url.host, opts.verify_ssl, opts.ca_bundle,
                                        opts.client_cert, opts.client_key, connect_timeout, req.url);
                }
                conn = tcp;
            } else {
                conn = TcpTlsConnection::connect(
                    req.parsed_url.host, req.parsed_url.effective_port(), use_tls,
                    opts.verify_ssl, opts.ca_bundle, opts.client_cert, opts.client_key,
                    connect_timeout, req.url);
            }
        }

        PreparedRequest wire_req = req;
        bool use_proxy_full_url = (has_proxy && !is_socks && !use_tls);
        if (use_proxy_full_url && proxy_url.has_auth() && !wire_req.headers.contains("Proxy-Authorization")) {
            wire_req.headers.set("Proxy-Authorization",
                                 "Basic " + detail::base64_encode(proxy_url.username + ":" + proxy_url.password));
        }

        std::string raw_req = wire::serialize_request(wire_req, use_proxy_full_url);
        conn->write_all(raw_req.data(), raw_req.size());

        wire::HttpResponseParser parser(req.method);
        char buf[8192];

        while (!parser.is_done()) {
            if (opts.stream && parser.headers_complete()) {
                Response res = parser.build_response(req);
                res.body.clear();
                res.content_consumed = false;
                res.stream_source = std::make_shared<PooledStreamSource>(
                    conn, &pool_, key, std::move(parser), read_timeout);
                return res;
            }

            size_t n = conn->read(buf, sizeof(buf), read_timeout);
            if (n == 0) {
                parser.finish_eof();
                break;
            }
            parser.feed(buf, n);
        }

        if (parser.should_close_connection()) {
            conn->close();
        } else {
            pool_.put(key, conn);
        }

        Response res = parser.build_response(req);
        res.body = compression::decompress_body(res.headers, res.body);
        return res;
    }
};

}  // namespace peregrinejet
