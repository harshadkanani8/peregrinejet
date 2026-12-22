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
// peregrinejet/url.hpp
//
// RFC 3986 URL parser, IDNA Punycode encoder, and relative URL resolver.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "common.hpp"
#include "exceptions.hpp"

namespace peregrinejet {

inline int default_port_for_scheme(const std::string& scheme) {
    std::string s = detail::to_lower(scheme);
    if (s == "http" || s == "ws") return 80;
    if (s == "https" || s == "wss") return 443;
    return 0;
}

// Re-quotes a URI: unquotes percent-encoded unreserved characters, then
// percent-encodes any illegal characters while preserving reserved delimiters.
inline std::string requote_uri(const std::string& uri) {
    static const std::string kSafe = "!#$%&'()*+,/:;=?@[]~";
    // Step 1: unquote unreserved
    std::string unquoted;
    unquoted.reserve(uri.size());
    for (size_t i = 0; i < uri.size(); ++i) {
        if (uri[i] == '%' && i + 2 < uri.size()) {
            int hi = detail::hex_val(uri[i + 1]);
            int lo = detail::hex_val(uri[i + 2]);
            if (hi >= 0 && lo >= 0) {
                unsigned char decoded = static_cast<unsigned char>((hi << 4) | lo);
                if (detail::is_unreserved_uri_char(decoded)) {
                    unquoted.push_back(static_cast<char>(decoded));
                    i += 2;
                    continue;
                }
            }
        }
        unquoted.push_back(uri[i]);
    }

    // Step 2: quote non-safe, non-unreserved chars
    std::ostringstream out;
    out.fill('0');
    out << std::hex << std::uppercase;
    for (size_t i = 0; i < unquoted.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(unquoted[i]);
        if (detail::is_unreserved_uri_char(c) || kSafe.find(static_cast<char>(c)) != std::string::npos) {
            out << static_cast<char>(c);
        } else {
            out << '%' << std::setw(2) << static_cast<int>(c);
        }
    }
    return out.str();
}

struct Url {
    std::string scheme;
    std::string username;
    std::string password;
    std::string host;
    int port = 0;          // 0 if not explicitly specified
    std::string path = "/";
    std::string query;
    std::string fragment;

    int effective_port() const {
        return (port > 0) ? port : default_port_for_scheme(scheme);
    }

    bool has_auth() const {
        return !username.empty() || !password.empty();
    }

    // Returns host[:port] (brackets IPv6 if needed)
    std::string host_port() const {
        std::string h = (host.find(':') != std::string::npos && host.front() != '[')
                            ? ("[" + host + "]")
                            : host;
        if (port > 0) {
            std::ostringstream oss;
            oss << h << ":" << port;
            return oss.str();
        }
        return h;
    }

    // Returns [user[:pass]@]host[:port]
    std::string netloc() const {
        std::string out;
        if (has_auth()) {
            out += detail::url_encode(username);
            if (!password.empty()) {
                out += ":" + detail::url_encode(password);
            }
            out += "@";
        }
        out += host_port();
        return out;
    }

    // Returns path[?query] (used as request-target for direct HTTP/1.1 requests)
    std::string path_url() const {
        std::string p = path.empty() ? "/" : path;
        if (!query.empty()) {
            p += "?" + query;
        }
        return p;
    }

    // Returns full normalized URL string
    std::string to_string() const {
        std::string out;
        if (!scheme.empty()) {
            out += scheme + "://";
        }
        out += netloc();
        out += path.empty() ? "/" : path;
        if (!query.empty()) {
            out += "?" + query;
        }
        if (!fragment.empty()) {
            out += "#" + fragment;
        }
        return out;
    }

    // Strips #fragment and user:pass@ (used for HTTP proxy request-target)
    std::string defrag_auth() const {
        std::string out = scheme + "://" + host_port();
        out += path.empty() ? "/" : path;
        if (!query.empty()) {
            out += "?" + query;
        }
        return out;
    }

    void append_query_params(const std::vector<std::pair<std::string, std::string> >& params) {
        if (params.empty()) return;
        std::string encoded = detail::form_encode(params);
        if (encoded.empty()) return;
        if (query.empty()) {
            query = encoded;
        } else {
            query += "&" + encoded;
        }
    }

    static Url parse(const std::string& raw_url) {
        std::string s = detail::ltrim_ws(raw_url);
        if (s.empty()) {
            throw InvalidURL("Invalid URL '': No URL supplied");
        }

        Url u;
        size_t pos = 0;

        // 1. Scheme
        size_t scheme_end = s.find("://");
        if (scheme_end == std::string::npos) {
            throw MissingSchema("Invalid URL '" + raw_url + "': No scheme supplied. Perhaps you meant https://" + s + "?");
        }
        u.scheme = detail::to_lower(s.substr(0, scheme_end));
        if (u.scheme.empty()) {
            throw MissingSchema("Invalid URL '" + raw_url + "': Empty scheme");
        }
        for (size_t i = 0; i < u.scheme.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(u.scheme[i]);
            if (!std::isalnum(c) && c != '+' && c != '-' && c != '.') {
                throw InvalidURL("Invalid scheme in URL: " + raw_url);
            }
        }
        pos = scheme_end + 3;

        // 2. Fragment
        size_t hash_pos = s.find('#', pos);
        if (hash_pos != std::string::npos) {
            u.fragment = s.substr(hash_pos + 1);
            s = s.substr(0, hash_pos);
        }

        // 3. Query
        size_t q_pos = s.find('?', pos);
        if (q_pos != std::string::npos) {
            u.query = s.substr(q_pos + 1);
            s = s.substr(0, q_pos);
        }

        // 4. Authority vs Path
        size_t slash_pos = s.find('/', pos);
        std::string authority;
        if (slash_pos == std::string::npos) {
            authority = s.substr(pos);
            u.path = "/";
        } else {
            authority = s.substr(pos, slash_pos - pos);
            u.path = s.substr(slash_pos);
            if (u.path.empty()) u.path = "/";
        }

        if (authority.empty()) {
            throw InvalidURL("Invalid URL '" + raw_url + "': No host supplied");
        }

        // 5. Userinfo in authority
        size_t at_pos = authority.rfind('@');
        std::string hostport = authority;
        if (at_pos != std::string::npos) {
            std::string userinfo = authority.substr(0, at_pos);
            hostport = authority.substr(at_pos + 1);
            size_t colon_pos = userinfo.find(':');
            if (colon_pos == std::string::npos) {
                u.username = detail::url_decode(userinfo);
            } else {
                u.username = detail::url_decode(userinfo.substr(0, colon_pos));
                u.password = detail::url_decode(userinfo.substr(colon_pos + 1));
            }
        }

        if (hostport.empty()) {
            throw InvalidURL("Invalid URL '" + raw_url + "': No host supplied");
        }

        // 6. Host & Port (supporting IPv6 [::1]:8080)
        if (hostport[0] == '[') {
            size_t close_bracket = hostport.find(']');
            if (close_bracket == std::string::npos) {
                throw InvalidURL("Invalid IPv6 host in URL: " + raw_url);
            }
            u.host = hostport.substr(1, close_bracket - 1);
            if (close_bracket + 1 < hostport.size()) {
                if (hostport[close_bracket + 1] != ':') {
                    throw InvalidURL("Invalid port separator after IPv6 host: " + raw_url);
                }
                u.port = parse_port(hostport.substr(close_bracket + 2), raw_url);
            }
        } else {
            size_t colon_pos = hostport.find(':');
            if (colon_pos != std::string::npos) {
                if (hostport.find(':', colon_pos + 1) != std::string::npos) {
                    throw InvalidURL("Invalid host/port in URL: " + raw_url);
                }
                u.host = hostport.substr(0, colon_pos);
                std::string port_str = hostport.substr(colon_pos + 1);
                if (!port_str.empty()) {
                    u.port = parse_port(port_str, raw_url);
                }
            } else {
                u.host = hostport;
            }
        }

        if (u.host.empty() || u.host[0] == '*' || u.host[0] == '.') {
            throw InvalidURL("URL has an invalid host label: " + raw_url);
        }
        if (!detail::is_ascii(u.host)) {
            u.host = encode_idna_host(u.host);
        }
        u.host = detail::to_lower(u.host);

        return u;
    }

    // RFC 3492 Punycode IDNA encoding for non-ASCII domain labels
    static std::string encode_idna_host(const std::string& host) {
        std::string out;
        size_t pos = 0;
        while (pos <= host.size()) {
            size_t dot = host.find('.', pos);
            std::string label = (dot == std::string::npos) ? host.substr(pos) : host.substr(pos, dot - pos);
            if (!out.empty()) out.push_back('.');
            if (detail::is_ascii(label)) {
                out += detail::to_lower(label);
            } else {
                out += "xn--" + punycode_encode_label(utf8_to_codepoints(label));
            }
            if (dot == std::string::npos) break;
            pos = dot + 1;
        }
        return out;
    }

    // Resolves a redirect Location (absolute, protocol-relative //, or relative path)
    // against this base URL.
    Url resolve_relative(const std::string& location) const {
        std::string loc = detail::trim(location);
        if (loc.empty()) return *this;

        // Protocol-relative: //example.com/path
        if (loc.compare(0, 2, "//") == 0) {
            Url resolved = Url::parse(scheme + ":" + loc);
            if (resolved.fragment.empty() && !fragment.empty()) {
                resolved.fragment = fragment;
            }
            return resolved;
        }

        // Absolute URL with scheme
        if (loc.find("://") != std::string::npos) {
            Url resolved = Url::parse(loc);
            if (resolved.fragment.empty() && !fragment.empty()) {
                resolved.fragment = fragment;
            }
            return resolved;
        }

        // Relative to current scheme + authority
        Url resolved = *this;
        resolved.query.clear();

        std::string target = loc;
        size_t hash_pos = target.find('#');
        if (hash_pos != std::string::npos) {
            resolved.fragment = target.substr(hash_pos + 1);
            target = target.substr(0, hash_pos);
        }

        size_t q_pos = target.find('?');
        if (q_pos != std::string::npos) {
            resolved.query = target.substr(q_pos + 1);
            target = target.substr(0, q_pos);
        }

        if (!target.empty()) {
            if (target[0] == '/') {
                resolved.path = normalize_path(target);
            } else {
                size_t last_slash = path.rfind('/');
                std::string base_dir = (last_slash == std::string::npos) ? "/" : path.substr(0, last_slash + 1);
                resolved.path = normalize_path(base_dir + target);
            }
        }
        return resolved;
    }

private:
    static int parse_port(const std::string& s, const std::string& raw_url) {
        if (s.empty()) throw InvalidURL("Empty port in URL: " + raw_url);
        for (size_t i = 0; i < s.size(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(s[i]))) {
                throw InvalidURL("Invalid port in URL: " + raw_url);
            }
        }
        long p = std::strtol(s.c_str(), nullptr, 10);
        if (p < 1 || p > 65535) {
            throw InvalidURL("Port out of range in URL: " + raw_url);
        }
        return static_cast<int>(p);
    }

    static std::string normalize_path(const std::string& raw_path) {
        std::vector<std::string> segments;
        bool trailing_slash = !raw_path.empty() && raw_path.back() == '/';
        size_t i = 0;
        while (i < raw_path.size()) {
            while (i < raw_path.size() && raw_path[i] == '/') ++i;
            if (i >= raw_path.size()) break;
            size_t j = raw_path.find('/', i);
            if (j == std::string::npos) j = raw_path.size();
            std::string seg = raw_path.substr(i, j - i);
            if (seg == "..") {
                if (!segments.empty()) segments.pop_back();
            } else if (seg != ".") {
                segments.push_back(seg);
            }
            i = j;
        }
        std::string out = "/";
        for (size_t k = 0; k < segments.size(); ++k) {
            if (k > 0) out.push_back('/');
            out += segments[k];
        }
        if (trailing_slash && out.size() > 1) out.push_back('/');
        return out;
    }

    static std::vector<uint32_t> utf8_to_codepoints(const std::string& s) {
        std::vector<uint32_t> cps;
        size_t i = 0;
        while (i < s.size()) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            uint32_t cp = 0;
            size_t extra = 0;
            if (c < 0x80) { cp = c; extra = 0; }
            else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
            else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
            else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
            else throw InvalidURL("Invalid UTF-8 in hostname");
            if (i + extra >= s.size()) throw InvalidURL("Truncated UTF-8 in hostname");
            for (size_t j = 1; j <= extra; ++j) {
                unsigned char cc = static_cast<unsigned char>(s[i + j]);
                if ((cc & 0xC0) != 0x80) throw InvalidURL("Invalid UTF-8 continuation in hostname");
                cp = (cp << 6) | (cc & 0x3F);
            }
            // Lowercase ASCII range
            if (cp >= 'A' && cp <= 'Z') cp += 32;
            cps.push_back(cp);
            i += 1 + extra;
        }
        return cps;
    }

    static char punycode_digit(uint32_t d) {
        return static_cast<char>((d < 26) ? ('a' + d) : ('0' + (d - 26)));
    }

    static uint32_t punycode_adapt(uint32_t delta, uint32_t numpoints, bool firsttime) {
        delta = firsttime ? (delta / 700) : (delta / 2);
        delta += delta / numpoints;
        uint32_t k = 0;
        while (delta > 455) {
            delta /= 35;
            k += 36;
        }
        return k + (36 * delta) / (delta + 38);
    }

    static std::string punycode_encode_label(const std::vector<uint32_t>& input) {
        std::string out;
        uint32_t n = 128;
        uint32_t delta = 0;
        uint32_t bias = 72;

        for (size_t i = 0; i < input.size(); ++i) {
            if (input[i] < 128) out.push_back(static_cast<char>(input[i]));
        }
        uint32_t h = static_cast<uint32_t>(out.size());
        uint32_t b = h;
        if (b > 0) out.push_back('-');

        while (h < input.size()) {
            uint32_t m = 0xFFFFFFFFu;
            for (size_t i = 0; i < input.size(); ++i) {
                if (input[i] >= n && input[i] < m) m = input[i];
            }
            delta += (m - n) * (h + 1);
            n = m;
            for (size_t i = 0; i < input.size(); ++i) {
                uint32_t c = input[i];
                if (c < n) ++delta;
                if (c == n) {
                    uint32_t q = delta;
                    for (uint32_t k = 36; ; k += 36) {
                        uint32_t t = (k <= bias) ? 1 : ((k >= bias + 26) ? 26 : (k - bias));
                        if (q < t) break;
                        out.push_back(punycode_digit(t + (q - t) % (36 - t)));
                        q = (q - t) / (36 - t);
                    }
                    out.push_back(punycode_digit(q));
                    bias = punycode_adapt(delta, h + 1, h == b);
                    delta = 0;
                    ++h;
                }
            }
            ++delta;
            ++n;
        }
        return out;
    }
};

}  // namespace peregrinejet
