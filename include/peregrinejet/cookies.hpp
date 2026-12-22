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
// peregrinejet/cookies.hpp
//
// Thread-safe RFC 6265 cookie jar with Set-Cookie parsing and domain/path matching.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "common.hpp"
#include "url.hpp"

namespace peregrinejet {

struct Cookie {
    std::string name;
    std::string value;
    std::string domain;
    std::string path = "/";
    int64_t expires = 0;
    bool has_expires = false;
    bool secure = false;
    bool http_only = false;
    bool host_only = true;
};

class CookieJar {
public:
    CookieJar() = default;

    CookieJar(const CookieJar& other) {
        std::lock_guard<std::mutex> lock(other.mu_);
        cookies_ = other.cookies_;
    }

    CookieJar& operator=(const CookieJar& other) {
        if (this == &other) return *this;
        std::vector<Cookie> copy;
        {
            std::lock_guard<std::mutex> lock(other.mu_);
            copy = other.cookies_;
        }
        std::lock_guard<std::mutex> lock(mu_);
        cookies_ = std::move(copy);
        return *this;
    }

    void set(const std::string& name,
             const std::string& value,
             const std::string& domain = "",
             const std::string& path = "/",
             bool secure = false,
             bool http_only = false) {
        Cookie c;
        c.name = name;
        c.value = value;
        c.domain = detail::to_lower(domain);
        c.path = path.empty() ? "/" : path;
        c.secure = secure;
        c.http_only = http_only;
        c.host_only = c.domain.empty();
        set_cookie(c);
    }

    void set_cookie(const Cookie& c) {
        std::lock_guard<std::mutex> lock(mu_);
        upsert_locked(c);
    }

    std::string get(const std::string& name,
                    const std::string& default_val = "",
                    const std::string& domain = "",
                    const std::string& path = "") const {
        std::lock_guard<std::mutex> lock(mu_);
        std::string dom = detail::to_lower(domain);
        int64_t now = static_cast<int64_t>(std::time(nullptr));
        for (size_t i = 0; i < cookies_.size(); ++i) {
            const Cookie& c = cookies_[i];
            if (c.name != name) continue;
            if (!dom.empty() && c.domain != dom) continue;
            if (!path.empty() && c.path != path) continue;
            if (c.has_expires && c.expires <= now) continue;
            return c.value;
        }
        return default_val;
    }

    bool contains(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mu_);
        int64_t now = static_cast<int64_t>(std::time(nullptr));
        for (size_t i = 0; i < cookies_.size(); ++i) {
            if (cookies_[i].name == name && (!cookies_[i].has_expires || cookies_[i].expires > now)) {
                return true;
            }
        }
        return false;
    }

    void remove(const std::string& name,
                const std::string& domain = "",
                const std::string& path = "") {
        std::lock_guard<std::mutex> lock(mu_);
        std::string dom = detail::to_lower(domain);
        cookies_.erase(
            std::remove_if(cookies_.begin(), cookies_.end(), [&](const Cookie& c) {
                if (c.name != name) return false;
                if (!dom.empty() && c.domain != dom) return false;
                if (!path.empty() && c.path != path) return false;
                return true;
            }),
            cookies_.end());
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mu_);
        cookies_.clear();
    }

    size_t size() const {
        std::lock_guard<std::mutex> lock(mu_);
        return cookies_.size();
    }

    std::map<std::string, std::string> to_dict() const {
        std::lock_guard<std::mutex> lock(mu_);
        std::map<std::string, std::string> out;
        int64_t now = static_cast<int64_t>(std::time(nullptr));
        for (size_t i = 0; i < cookies_.size(); ++i) {
            if (!cookies_[i].has_expires || cookies_[i].expires > now) {
                out[cookies_[i].name] = cookies_[i].value;
            }
        }
        return out;
    }

    void extract_from_response(const Url& req_url,
                               const std::vector<std::string>& raw_set_cookies) {
        if (raw_set_cookies.empty()) return;
        std::lock_guard<std::mutex> lock(mu_);
        int64_t now = static_cast<int64_t>(std::time(nullptr));

        for (size_t i = 0; i < raw_set_cookies.size(); ++i) {
            Cookie c;
            if (!parse_set_cookie(raw_set_cookies[i], req_url, now, c)) {
                continue;
            }
            if (c.has_expires && c.expires <= now) {
                // Expired / Max-Age=0 deletes matching cookie
                cookies_.erase(
                    std::remove_if(cookies_.begin(), cookies_.end(), [&](const Cookie& existing) {
                        return existing.name == c.name &&
                               existing.domain == c.domain &&
                               existing.path == c.path;
                    }),
                    cookies_.end());
            } else {
                upsert_locked(c);
            }
        }
    }

    std::string cookie_header_for(const Url& url) const {
        std::lock_guard<std::mutex> lock(mu_);
        int64_t now = static_cast<int64_t>(std::time(nullptr));
        std::vector<const Cookie*> matched;

        for (size_t i = 0; i < cookies_.size(); ++i) {
            const Cookie& c = cookies_[i];
            if (c.has_expires && c.expires <= now) continue;
            if (c.secure && url.scheme != "https") continue;
            if (!domain_matches(url.host, c)) continue;
            if (!path_matches(url.path, c.path)) continue;
            matched.push_back(&c);
        }

        if (matched.empty()) return "";

        // RFC 6265: sort by longest path first
        std::sort(matched.begin(), matched.end(), [](const Cookie* a, const Cookie* b) {
            return a->path.size() > b->path.size();
        });

        std::string hdr;
        for (size_t i = 0; i < matched.size(); ++i) {
            if (i > 0) hdr += "; ";
            hdr += matched[i]->name + "=" + matched[i]->value;
        }
        return hdr;
    }

private:
    mutable std::mutex mu_;
    std::vector<Cookie> cookies_;

    void upsert_locked(const Cookie& c) {
        for (size_t i = 0; i < cookies_.size(); ++i) {
            if (cookies_[i].name == c.name &&
                cookies_[i].domain == c.domain &&
                cookies_[i].path == c.path) {
                cookies_[i] = c;
                return;
            }
        }
        cookies_.push_back(c);
    }

    static bool domain_matches(const std::string& req_host, const Cookie& c) {
        if (c.domain.empty()) return true;  // supercookie (set without domain)
        if (c.host_only) return req_host == c.domain;
        if (req_host == c.domain) return true;
        if (req_host.size() > c.domain.size() + 1) {
            size_t pos = req_host.size() - c.domain.size();
            if (req_host[pos - 1] == '.' && req_host.compare(pos, c.domain.size(), c.domain) == 0) {
                return true;
            }
        }
        return false;
    }

    static bool path_matches(const std::string& req_path, const std::string& cookie_path) {
        std::string p = req_path.empty() ? "/" : req_path;
        std::string cp = cookie_path.empty() ? "/" : cookie_path;
        if (p == cp) return true;
        if (p.compare(0, cp.size(), cp) == 0) {
            if (cp.back() == '/') return true;
            if (p.size() > cp.size() && p[cp.size()] == '/') return true;
        }
        return false;
    }

    static std::string default_cookie_path(const std::string& req_path) {
        if (req_path.empty() || req_path[0] != '/') return "/";
        size_t last_slash = req_path.rfind('/');
        if (last_slash == 0 || last_slash == std::string::npos) return "/";
        return req_path.substr(0, last_slash);
    }

    static bool parse_set_cookie(const std::string& header,
                                 const Url& req_url,
                                 int64_t now,
                                 Cookie& out) {
        size_t first_semi = header.find(';');
        std::string nv = (first_semi == std::string::npos) ? header : header.substr(0, first_semi);
        size_t eq = nv.find('=');
        if (eq == std::string::npos) return false;

        out.name = detail::trim(nv.substr(0, eq));
        out.value = detail::trim(nv.substr(eq + 1));
        if (out.name.empty()) return false;

        out.domain = req_url.host;
        out.host_only = true;
        out.path = default_cookie_path(req_url.path);

        if (first_semi == std::string::npos) return true;

        size_t pos = first_semi + 1;
        while (pos < header.size()) {
            size_t next = header.find(';', pos);
            std::string attr = (next == std::string::npos) ? header.substr(pos) : header.substr(pos, next - pos);
            pos = (next == std::string::npos) ? header.size() : next + 1;

            attr = detail::trim(attr);
            if (attr.empty()) continue;

            size_t aeq = attr.find('=');
            std::string key = detail::to_lower(detail::trim((aeq == std::string::npos) ? attr : attr.substr(0, aeq)));
            std::string val = (aeq == std::string::npos) ? "" : detail::trim(attr.substr(aeq + 1));

            if (key == "domain" && !val.empty()) {
                if (val[0] == '.') val.erase(0, 1);
                val = detail::to_lower(val);
                // Reject if domain does not domain-match the request host
                Cookie tmp;
                tmp.domain = val;
                tmp.host_only = false;
                if (domain_matches(req_url.host, tmp)) {
                    out.domain = val;
                    out.host_only = false;
                }
            } else if (key == "path" && !val.empty() && val[0] == '/') {
                out.path = val;
            } else if (key == "secure") {
                out.secure = true;
            } else if (key == "httponly") {
                out.http_only = true;
            } else if (key == "max-age" && !val.empty()) {
                long secs = std::strtol(val.c_str(), nullptr, 10);
                out.has_expires = true;
                out.expires = (secs <= 0) ? (now - 1) : (now + static_cast<int64_t>(secs));
            } else if (key == "expires" && !val.empty() && !out.has_expires) {
                int64_t exp_ts = 0;
                if (parse_http_date(val, exp_ts)) {
                    out.has_expires = true;
                    out.expires = exp_ts;
                }
            }
        }
        return true;
    }

    static bool parse_http_date(const std::string& date_str, int64_t& out_epoch) {
        static const char* kMonths[12] = {
            "jan", "feb", "mar", "apr", "may", "jun",
            "jul", "aug", "sep", "oct", "nov", "dec"
        };
        // Strip day-of-week prefix if present ("Wed, 21 Oct 2015 07:28:00 GMT")
        std::string s = detail::trim(date_str);
        size_t comma = s.find(',');
        if (comma != std::string::npos) {
            s = detail::trim(s.substr(comma + 1));
        }
        // Replace '-' with ' ' for RFC 850 ("21-Oct-15 07:28:00 GMT")
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '-') s[i] = ' ';
        }

        std::istringstream iss(s);
        int day = 0, year = 0, hh = 0, mm = 0, ss = 0;
        std::string mon_str, time_str, tz_str;
        if (!(iss >> day >> mon_str >> year >> time_str)) return false;

        int mon = -1;
        std::string mon_low = detail::to_lower(mon_str);
        for (int i = 0; i < 12; ++i) {
            if (mon_low == kMonths[i]) {
                mon = i;
                break;
            }
        }
        if (mon < 0) return false;
        if (year < 100) year += (year >= 70) ? 1900 : 2000;

        char c1 = 0, c2 = 0;
        std::istringstream tss(time_str);
        if (!(tss >> hh >> c1 >> mm >> c2 >> ss) || c1 != ':' || c2 != ':') return false;

        struct std::tm tm_val;
        std::memset(&tm_val, 0, sizeof(tm_val));
        tm_val.tm_mday = day;
        tm_val.tm_mon = mon;
        tm_val.tm_year = year - 1900;
        tm_val.tm_hour = hh;
        tm_val.tm_min = mm;
        tm_val.tm_sec = ss;

#ifdef _WIN32
        std::time_t t = ::_mkgmtime(&tm_val);
#else
        std::time_t t = ::timegm(&tm_val);
#endif
        if (t == static_cast<std::time_t>(-1)) return false;
        out_epoch = static_cast<int64_t>(t);
        return true;
    }
};

}  // namespace peregrinejet
