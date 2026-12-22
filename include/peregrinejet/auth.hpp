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
// peregrinejet/auth.hpp
//
// Authentication handlers for Basic, Proxy, Bearer, and Digest schemes.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <cctype>
#include <ctime>
#include <functional>
#include <map>
#include <mutex>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sstream>
#include <string>

#include "common.hpp"
#include "request.hpp"
#include "response.hpp"
#include "structures.hpp"

namespace peregrinejet {

// ============================================================================
// Base Auth Interface
// ============================================================================
class AuthBase {
public:
    virtual ~AuthBase() = default;
    virtual void apply(PreparedRequest& req) = 0;

    // Optional challenge-response hook (e.g. 401 Digest retry).
    // Returns true if `res` was replaced with a retried response.
    virtual bool on_response(Response& /*res*/,
                             const std::function<Response(PreparedRequest&)>& /*resend*/) {
        return false;
    }
};

// ============================================================================
// HTTPBasicAuth
// ============================================================================
class HTTPBasicAuth : public AuthBase {
public:
    HTTPBasicAuth(std::string username, std::string password)
        : username_(std::move(username)), password_(std::move(password)) {}

    void apply(PreparedRequest& req) override {
        req.headers.set("Authorization", "Basic " + detail::base64_encode(username_ + ":" + password_));
    }

    const std::string& username() const { return username_; }
    const std::string& password() const { return password_; }

private:
    std::string username_;
    std::string password_;
};

// ============================================================================
// HTTPProxyAuth
// ============================================================================
class HTTPProxyAuth : public AuthBase {
public:
    HTTPProxyAuth(std::string username, std::string password)
        : username_(std::move(username)), password_(std::move(password)) {}

    void apply(PreparedRequest& req) override {
        req.headers.set("Proxy-Authorization", "Basic " + detail::base64_encode(username_ + ":" + password_));
    }

private:
    std::string username_;
    std::string password_;
};

// ============================================================================
// BearerAuth (JWT / OAuth2 Bearer Token)
// ============================================================================
class BearerAuth : public AuthBase {
public:
    explicit BearerAuth(std::string token) : token_(std::move(token)) {}

    void apply(PreparedRequest& req) override {
        req.headers.set("Authorization", "Bearer " + token_);
    }

private:
    std::string token_;
};

// ============================================================================
// HTTPDigestAuth (RFC 2617 / 7616: MD5, MD5-SESS, SHA-256, SHA-512)
// ============================================================================
class HTTPDigestAuth : public AuthBase {
public:
    HTTPDigestAuth(std::string username, std::string password)
        : username_(std::move(username)), password_(std::move(password)) {}

    void apply(PreparedRequest& req) override {
        std::lock_guard<std::mutex> lock(mu_);
        if (!last_nonce_.empty()) {
            std::string hdr = build_digest_header_locked(req.method, req.path_url());
            if (!hdr.empty()) {
                req.headers.set("Authorization", hdr);
            }
        }
    }

    bool on_response(Response& res,
                     const std::function<Response(PreparedRequest&)>& resend) override {
        if (res.status_code != codes::unauthorized) return false;
        std::string www_auth = res.headers.get("WWW-Authenticate");
        if (detail::to_lower(www_auth).find("digest") == std::string::npos) {
            return false;
        }

        std::string auth_hdr;
        {
            std::lock_guard<std::mutex> lock(mu_);
            parse_challenge_locked(www_auth);
            auth_hdr = build_digest_header_locked(res.request.method, res.request.path_url());
        }
        if (auth_hdr.empty()) return false;

        PreparedRequest retry_req = res.request;
        retry_req.headers.set("Authorization", auth_hdr);
        Response next_res = resend(retry_req);
        next_res.history.push_back(res);
        res = std::move(next_res);
        return true;
    }

    // Exposed for unit testing challenge parsing & header generation
    std::string build_digest_header(const std::string& method,
                                    const std::string& uri,
                                    const std::string& www_authenticate_header) {
        std::lock_guard<std::mutex> lock(mu_);
        parse_challenge_locked(www_authenticate_header);
        return build_digest_header_locked(method, uri);
    }

private:
    std::string username_;
    std::string password_;
    std::mutex mu_;
    std::map<std::string, std::string> chal_;
    std::string last_nonce_;
    unsigned int nonce_count_ = 0;

    static std::string hash_hex(const EVP_MD* md, const std::string& data) {
        unsigned char digest[EVP_MAX_MD_SIZE];
        unsigned int dlen = 0;
        EVP_MD_CTX* ctx = EVP_MD_CTX_new();
        if (!ctx) return "";
        EVP_DigestInit_ex(ctx, md, nullptr);
        EVP_DigestUpdate(ctx, data.data(), data.size());
        EVP_DigestFinal_ex(ctx, digest, &dlen);
        EVP_MD_CTX_free(ctx);

        static const char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(dlen * 2);
        for (unsigned int i = 0; i < dlen; ++i) {
            out.push_back(kHex[(digest[i] >> 4) & 0xF]);
            out.push_back(kHex[digest[i] & 0xF]);
        }
        return out;
    }

    static std::string generate_cnonce() {
        unsigned char buf[8];
        if (RAND_bytes(buf, sizeof(buf)) != 1) {
            std::time_t t = std::time(nullptr);
            for (size_t i = 0; i < sizeof(buf); ++i) {
                buf[i] = static_cast<unsigned char>((t >> ((i % 4) * 8)) ^ (i * 31));
            }
        }
        static const char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(16);
        for (size_t i = 0; i < sizeof(buf); ++i) {
            out.push_back(kHex[(buf[i] >> 4) & 0xF]);
            out.push_back(kHex[buf[i] & 0xF]);
        }
        return out;
    }

    void parse_challenge_locked(const std::string& header) {
        chal_.clear();
        std::string s = detail::trim(header);
        if (detail::to_lower(s).compare(0, 7, "digest ") == 0) {
            s = s.substr(7);
        }

        size_t pos = 0;
        while (pos < s.size()) {
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == ',')) ++pos;
            if (pos >= s.size()) break;

            size_t eq = s.find('=', pos);
            if (eq == std::string::npos) break;
            std::string key = detail::to_lower(detail::trim(s.substr(pos, eq - pos)));
            pos = eq + 1;

            std::string val;
            if (pos < s.size() && s[pos] == '"') {
                ++pos;
                while (pos < s.size()) {
                    if (s[pos] == '\\' && pos + 1 < s.size()) {
                        val.push_back(s[pos + 1]);
                        pos += 2;
                    } else if (s[pos] == '"') {
                        ++pos;
                        break;
                    } else {
                        val.push_back(s[pos++]);
                    }
                }
            } else {
                size_t comma = s.find(',', pos);
                if (comma == std::string::npos) {
                    val = detail::trim(s.substr(pos));
                    pos = s.size();
                } else {
                    val = detail::trim(s.substr(pos, comma - pos));
                    pos = comma + 1;
                }
            }
            chal_[key] = val;
        }
    }

    std::string build_digest_header_locked(const std::string& method, const std::string& uri) {
        auto it_realm = chal_.find("realm");
        auto it_nonce = chal_.find("nonce");
        if (it_realm == chal_.end() || it_nonce == chal_.end()) return "";

        const std::string& realm = it_realm->second;
        const std::string& nonce = it_nonce->second;
        std::string qop = chal_.count("qop") ? chal_["qop"] : "";
        std::string algo = chal_.count("algorithm") ? detail::to_upper(chal_["algorithm"]) : "MD5";
        std::string opaque = chal_.count("opaque") ? chal_["opaque"] : "";

        const EVP_MD* md = nullptr;
        if (algo == "MD5" || algo == "MD5-SESS") md = EVP_md5();
        else if (algo == "SHA") md = EVP_sha1();
        else if (algo == "SHA-256") md = EVP_sha256();
        else if (algo == "SHA-512") md = EVP_sha512();
        else return "";

        if (nonce == last_nonce_) {
            ++nonce_count_;
        } else {
            nonce_count_ = 1;
            last_nonce_ = nonce;
        }

        char nc_buf[16];
        std::snprintf(nc_buf, sizeof(nc_buf), "%08x", nonce_count_);
        std::string ncvalue(nc_buf);
        std::string cnonce = generate_cnonce();

        std::string ha1 = hash_hex(md, username_ + ":" + realm + ":" + password_);
        if (algo == "MD5-SESS") {
            ha1 = hash_hex(md, ha1 + ":" + nonce + ":" + cnonce);
        }
        std::string ha2 = hash_hex(md, method + ":" + uri);

        std::string respdig;
        bool use_qop_auth = false;
        if (qop.empty()) {
            respdig = hash_hex(md, ha1 + ":" + nonce + ":" + ha2);
        } else if (qop == "auth" || qop.find("auth") != std::string::npos) {
            use_qop_auth = true;
            respdig = hash_hex(md, ha1 + ":" + nonce + ":" + ncvalue + ":" + cnonce + ":auth:" + ha2);
        } else {
            return "";
        }

        std::ostringstream hdr;
        hdr << "Digest username=\"" << username_ << "\", "
            << "realm=\"" << realm << "\", "
            << "nonce=\"" << nonce << "\", "
            << "uri=\"" << uri << "\", "
            << "response=\"" << respdig << "\"";
        if (!opaque.empty()) hdr << ", opaque=\"" << opaque << "\"";
        if (chal_.count("algorithm")) hdr << ", algorithm=\"" << chal_["algorithm"] << "\"";
        if (use_qop_auth) hdr << ", qop=\"auth\", nc=" << ncvalue << ", cnonce=\"" << cnonce << "\"";
        return hdr.str();
    }
};

}  // namespace peregrinejet
