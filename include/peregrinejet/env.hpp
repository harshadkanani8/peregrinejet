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
// peregrinejet/env.hpp
//
// Environment proxy resolution, NO_PROXY CIDR bypass, CA bundle, and .netrc lookup.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>

#include "common.hpp"
#include "url.hpp"

namespace peregrinejet {
namespace env {

inline std::string get_env_ci(const std::string& lower_key) {
    const char* v = std::getenv(lower_key.c_str());
    if (v && *v) return std::string(v);
    std::string upper = detail::to_upper(lower_key);
    v = std::getenv(upper.c_str());
    if (v && *v) return std::string(v);
    return "";
}

inline bool parse_ipv4(const std::string& ip, uint32_t& out) {
    int parts[4] = {0, 0, 0, 0};
    int idx = 0;
    size_t pos = 0;
    while (pos < ip.size() && idx < 4) {
        size_t dot = ip.find('.', pos);
        std::string seg = (dot == std::string::npos) ? ip.substr(pos) : ip.substr(pos, dot - pos);
        if (seg.empty() || seg.size() > 3) return false;
        for (size_t i = 0; i < seg.size(); ++i) {
            if (seg[i] < '0' || seg[i] > '9') return false;
        }
        int val = std::atoi(seg.c_str());
        if (val < 0 || val > 255) return false;
        parts[idx++] = val;
        if (dot == std::string::npos) {
            pos = ip.size();
        } else {
            pos = dot + 1;
        }
    }
    if (idx != 4 || pos != ip.size()) return false;
    out = (static_cast<uint32_t>(parts[0]) << 24) |
          (static_cast<uint32_t>(parts[1]) << 16) |
          (static_cast<uint32_t>(parts[2]) << 8) |
          static_cast<uint32_t>(parts[3]);
    return true;
}

inline bool address_in_cidr(const std::string& ip_str, const std::string& cidr) {
    size_t slash = cidr.find('/');
    if (slash == std::string::npos) return false;
    uint32_t ip = 0, net = 0;
    if (!parse_ipv4(ip_str, ip)) return false;
    if (!parse_ipv4(cidr.substr(0, slash), net)) return false;

    int bits = std::atoi(cidr.substr(slash + 1).c_str());
    if (bits < 1 || bits > 32) return false;
    uint32_t mask = (bits == 32) ? 0xFFFFFFFFu : (~0u << (32 - bits));
    return (ip & mask) == (net & mask);
}

// Checks whether `url` matches NO_PROXY rules and should bypass proxies
inline bool should_bypass_proxies(const Url& url, const std::string& explicit_no_proxy = "") {
    if (url.host.empty()) return true;
    std::string no_proxy = explicit_no_proxy.empty() ? get_env_ci("no_proxy") : explicit_no_proxy;
    if (no_proxy.empty()) return false;

    std::string host = detail::to_lower(url.host);
    std::string host_with_port = host;
    if (url.port > 0) {
        std::ostringstream oss;
        oss << host << ":" << url.port;
        host_with_port = oss.str();
    }

    uint32_t ipv4_dummy = 0;
    bool is_ip = parse_ipv4(host, ipv4_dummy);

    std::istringstream iss(no_proxy);
    std::string item;
    while (std::getline(iss, item, ',')) {
        item = detail::to_lower(detail::trim(item));
        if (item.empty()) continue;
        if (item == "*") return true;

        if (is_ip) {
            if (item.find('/') != std::string::npos) {
                if (address_in_cidr(host, item)) return true;
            } else if (host == item || host_with_port == item) {
                return true;
            }
        } else {
            if (!item.empty() && item[0] == '.') item.erase(0, 1);
            if (host == item || host_with_port == item) return true;
            std::string suffix = "." + item;
            if (host.size() > suffix.size() &&
                host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0) {
                return true;
            }
            if (host_with_port.size() > suffix.size() &&
                host_with_port.compare(host_with_port.size() - suffix.size(), suffix.size(), suffix) == 0) {
                return true;
            }
        }
    }
    return false;
}

// Selects the most specific matching proxy URL for `url`
inline std::string select_proxy(const Url& url, const std::map<std::string, std::string>& proxies) {
    if (proxies.empty()) return "";
    std::string keys[4] = {
        url.scheme + "://" + url.host,
        url.scheme,
        "all://" + url.host,
        "all"
    };
    for (int i = 0; i < 4; ++i) {
        auto it = proxies.find(keys[i]);
        if (it != proxies.end() && !it->second.empty()) {
            return it->second;
        }
    }
    return "";
}

// Resolves effective proxy mappings from explicit options and environment variables
inline std::map<std::string, std::string> resolve_proxies(
    const Url& url,
    const std::map<std::string, std::string>& explicit_proxies,
    bool trust_env) {
    std::map<std::string, std::string> out = explicit_proxies;
    if (!trust_env) return out;

    std::string no_proxy;
    auto np_it = out.find("no_proxy");
    if (np_it != out.end()) no_proxy = np_it->second;

    if (should_bypass_proxies(url, no_proxy)) {
        return out;
    }

    std::string scheme_proxy = get_env_ci(url.scheme + "_proxy");
    if (scheme_proxy.empty()) {
        scheme_proxy = get_env_ci("all_proxy");
    }
    if (!scheme_proxy.empty() && out.find(url.scheme) == out.end()) {
        out[url.scheme] = scheme_proxy;
    }
    return out;
}

inline std::string env_ca_bundle() {
    std::string ca = get_env_ci("REQUESTS_CA_BUNDLE");
    if (!ca.empty()) return ca;
    return get_env_ci("CURL_CA_BUNDLE");
}

// Parses ~/.netrc (or $NETRC) for `machine <host> login <u> password <p>`
inline bool get_netrc_auth(const Url& url, std::string& out_user, std::string& out_pass) {
    if (url.host.empty()) return false;
    std::string netrc_path;
    const char* env_netrc = std::getenv("NETRC");
    if (env_netrc && *env_netrc) {
        netrc_path = env_netrc;
    } else {
        const char* home = std::getenv("HOME");
        if (!home) home = std::getenv("USERPROFILE");
        if (!home) return false;
        netrc_path = std::string(home) + "/.netrc";
    }

    std::ifstream in(netrc_path.c_str());
    if (!in) return false;

    std::string tok;
    std::string cur_machine, cur_login, cur_pass;
    bool in_target = false;

    while (in >> tok) {
        if (tok == "machine") {
            if (in_target && (!cur_login.empty() || !cur_pass.empty())) {
                out_user = cur_login;
                out_pass = cur_pass;
                return true;
            }
            in >> cur_machine;
            cur_login.clear();
            cur_pass.clear();
            in_target = (detail::to_lower(cur_machine) == url.host);
        } else if (tok == "default") {
            if (in_target && (!cur_login.empty() || !cur_pass.empty())) {
                out_user = cur_login;
                out_pass = cur_pass;
                return true;
            }
            cur_login.clear();
            cur_pass.clear();
            in_target = true;
        } else if (tok == "login" && in_target) {
            in >> cur_login;
        } else if (tok == "password" && in_target) {
            in >> cur_pass;
        } else if (tok == "account" && in_target) {
            std::string dummy;
            in >> dummy;
        }
    }

    if (in_target && (!cur_login.empty() || !cur_pass.empty())) {
        out_user = cur_login;
        out_pass = cur_pass;
        return true;
    }
    return false;
}

}  // namespace env
}  // namespace peregrinejet
