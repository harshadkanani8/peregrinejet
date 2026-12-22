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
// peregrinejet/structures.hpp
//
// CaseInsensitiveMap header container and HTTP status code constants and helpers.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <cstddef>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "common.hpp"

namespace peregrinejet {

// ============================================================================
// CaseInsensitiveMap
//
// Stores keys case-insensitively for lookups while preserving insertion order
// and the original casing of the most recently set key.
// ============================================================================
class CaseInsensitiveMap {
public:
    using Entry = std::pair<std::string, std::string>;
    using iterator = std::vector<Entry>::iterator;
    using const_iterator = std::vector<Entry>::const_iterator;

    CaseInsensitiveMap() = default;

    CaseInsensitiveMap(std::initializer_list<Entry> init) {
        for (const auto& kv : init) {
            set(kv.first, kv.second);
        }
    }

    void set(const std::string& key, const std::string& value) {
        std::string lower = detail::to_lower(key);
        auto it = index_.find(lower);
        if (it != index_.end()) {
            entries_[it->second] = Entry(key, value);
        } else {
            index_[lower] = entries_.size();
            entries_.push_back(Entry(key, value));
        }
    }

    std::string& operator[](const std::string& key) {
        std::string lower = detail::to_lower(key);
        auto it = index_.find(lower);
        if (it != index_.end()) {
            entries_[it->second].first = key;
            return entries_[it->second].second;
        }
        index_[lower] = entries_.size();
        entries_.push_back(Entry(key, ""));
        return entries_.back().second;
    }

    bool contains(const std::string& key) const {
        return index_.find(detail::to_lower(key)) != index_.end();
    }

    std::string get(const std::string& key, const std::string& default_val = "") const {
        auto it = index_.find(detail::to_lower(key));
        if (it == index_.end()) return default_val;
        return entries_[it->second].second;
    }

    const std::string& at(const std::string& key) const {
        auto it = index_.find(detail::to_lower(key));
        if (it == index_.end()) {
            throw std::out_of_range("CaseInsensitiveMap::at: key not found: " + key);
        }
        return entries_[it->second].second;
    }

    bool erase(const std::string& key) {
        std::string lower = detail::to_lower(key);
        auto it = index_.find(lower);
        if (it == index_.end()) return false;
        size_t pos = it->second;
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(pos));
        index_.erase(it);
        for (auto& kv : index_) {
            if (kv.second > pos) {
                --kv.second;
            }
        }
        return true;
    }

    void clear() {
        entries_.clear();
        index_.clear();
    }

    bool empty() const { return entries_.empty(); }
    size_t size() const { return entries_.size(); }

    iterator begin() { return entries_.begin(); }
    iterator end() { return entries_.end(); }
    const_iterator begin() const { return entries_.begin(); }
    const_iterator end() const { return entries_.end(); }

    bool operator==(const CaseInsensitiveMap& other) const {
        if (size() != other.size()) return false;
        for (const auto& kv : index_) {
            auto oit = other.index_.find(kv.first);
            if (oit == other.index_.end()) return false;
            if (entries_[kv.second].second != other.entries_[oit->second].second) return false;
        }
        return true;
    }

    bool operator!=(const CaseInsensitiveMap& other) const {
        return !(*this == other);
    }

private:
    std::vector<Entry> entries_;
    std::map<std::string, size_t> index_;
};

// ============================================================================
// HTTP Status Codes
// ============================================================================
namespace codes {

enum Code {
    // Informational
    continue_status = 100,
    switching_protocols = 101,
    processing = 102,
    early_hints = 103,

    // Success
    ok = 200,
    created = 201,
    accepted = 202,
    non_authoritative_info = 203,
    no_content = 204,
    reset_content = 205,
    partial_content = 206,
    multi_status = 207,
    already_reported = 208,
    im_used = 226,

    // Redirection
    multiple_choices = 300,
    moved_permanently = 301,
    moved = 301,
    found = 302,
    see_other = 303,
    other = 303,
    not_modified = 304,
    use_proxy = 305,
    temporary_redirect = 307,
    permanent_redirect = 308,

    // Client Error
    bad_request = 400,
    unauthorized = 401,
    payment_required = 402,
    forbidden = 403,
    not_found = 404,
    method_not_allowed = 405,
    not_acceptable = 406,
    proxy_authentication_required = 407,
    request_timeout = 408,
    conflict = 409,
    gone = 410,
    length_required = 411,
    precondition_failed = 412,
    content_too_large = 413,
    uri_too_long = 414,
    unsupported_media_type = 415,
    range_not_satisfiable = 416,
    expectation_failed = 417,
    teapot = 418,
    misdirected_request = 421,
    unprocessable_entity = 422,
    locked = 423,
    failed_dependency = 424,
    too_early = 425,
    upgrade_required = 426,
    precondition_required = 428,
    too_many_requests = 429,
    header_fields_too_large = 431,
    unavailable_for_legal_reasons = 451,

    // Server Error
    internal_server_error = 500,
    not_implemented = 501,
    bad_gateway = 502,
    service_unavailable = 503,
    gateway_timeout = 504,
    http_version_not_supported = 505,
    insufficient_storage = 507,
    not_extended = 510,
    network_authentication_required = 511
};

inline bool is_redirect_status(int status_code) {
    return status_code == moved_permanently ||
           status_code == found ||
           status_code == see_other ||
           status_code == temporary_redirect ||
           status_code == permanent_redirect;
}

inline const char* reason_phrase(int status_code) {
    switch (status_code) {
        case 100: return "Continue";
        case 101: return "Switching Protocols";
        case 200: return "OK";
        case 201: return "Created";
        case 202: return "Accepted";
        case 204: return "No Content";
        case 206: return "Partial Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 303: return "See Other";
        case 304: return "Not Modified";
        case 307: return "Temporary Redirect";
        case 308: return "Permanent Redirect";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 407: return "Proxy Authentication Required";
        case 408: return "Request Timeout";
        case 409: return "Conflict";
        case 410: return "Gone";
        case 413: return "Payload Too Large";
        case 415: return "Unsupported Media Type";
        case 418: return "I'm a teapot";
        case 422: return "Unprocessable Entity";
        case 429: return "Too Many Requests";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        case 504: return "Gateway Timeout";
        default: return "";
    }
}

}  // namespace codes
}  // namespace peregrinejet
