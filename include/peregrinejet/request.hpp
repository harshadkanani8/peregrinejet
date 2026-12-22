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
// peregrinejet/request.hpp
//
// Request, RequestOptions, and PreparedRequest two-stage request model.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "common.hpp"
#include "exceptions.hpp"
#include "json.hpp"
#include "multipart.hpp"
#include "structures.hpp"
#include "url.hpp"

namespace peregrinejet {

using QueryParams = std::vector<std::pair<std::string, std::string> >;
using FormFields = std::vector<std::pair<std::string, std::string> >;

struct RequestOptions {
    QueryParams params;
    CaseInsensitiveMap headers;
    std::map<std::string, std::string> cookies;

    std::string data;
    FormFields form;
    Json json;
    bool has_json = false;
    std::vector<FormFile> files;

    std::string auth_user;
    std::string auth_pass;
    bool has_basic_auth = false;

    int timeout_ms = 30000;          // Default 30s (0 = no timeout)
    int connect_timeout_ms = -1;     // -1 => inherit timeout_ms
    int read_timeout_ms = -1;        // -1 => inherit timeout_ms

    bool allow_redirects = true;
    bool stream = false;

    bool verify_ssl = true;
    std::string ca_bundle;
    std::string client_cert;
    std::string client_key;

    std::map<std::string, std::string> proxies;
};

class PreparedRequest {
public:
    std::string method;
    std::string url;
    Url parsed_url;
    CaseInsensitiveMap headers;
    std::string body;

    std::string path_url() const {
        return parsed_url.path_url();
    }

    void prepare(const std::string& raw_method,
                 const std::string& raw_url,
                 const QueryParams& params = QueryParams(),
                 const CaseInsensitiveMap& raw_headers = CaseInsensitiveMap(),
                 const std::string& raw_data = "",
                 const FormFields& form = FormFields(),
                 const Json& json_payload = Json(),
                 bool has_json = false,
                 const std::vector<FormFile>& files = std::vector<FormFile>(),
                 const std::string& basic_user = "",
                 const std::string& basic_pass = "",
                 bool has_basic_auth = false,
                 const std::string& cookie_header = "") {
        prepare_method(raw_method);
        prepare_url(raw_url, params);
        prepare_headers(raw_headers);
        prepare_cookies(cookie_header);
        prepare_body(raw_data, form, json_payload, has_json, files);
        prepare_auth(basic_user, basic_pass, has_basic_auth);
    }

    void prepare_method(const std::string& raw_method) {
        method = detail::to_upper(detail::trim(raw_method));
        if (method.empty()) {
            throw RequestException("HTTP method must not be empty");
        }
    }

    void prepare_url(const std::string& raw_url, const QueryParams& params) {
        Url u = Url::parse(raw_url);
        u.append_query_params(params);
        u.path = requote_uri(u.path);
        parsed_url = u;
        url = u.to_string();
    }

    void prepare_headers(const CaseInsensitiveMap& raw_headers) {
        headers.clear();
        for (const auto& kv : raw_headers) {
            if (!detail::is_valid_header_name(kv.first)) {
                throw InvalidHeader("Invalid header name: " + kv.first);
            }
            if (!detail::is_valid_header_value(kv.second)) {
                throw InvalidHeader("Invalid header value for '" + kv.first + "'");
            }
            headers.set(kv.first, kv.second);
        }
    }

    void prepare_cookies(const std::string& cookie_header) {
        if (!cookie_header.empty() && !headers.contains("Cookie")) {
            headers.set("Cookie", cookie_header);
        }
    }

    void prepare_body(const std::string& raw_data,
                      const FormFields& form,
                      const Json& json_payload,
                      bool has_json,
                      const std::vector<FormFile>& files) {
        body.clear();
        std::string content_type;

        if (!files.empty()) {
            if (!raw_data.empty()) {
                throw RequestException("Cannot combine raw string data with multipart files");
            }
            auto mp = MultipartEncoder::encode(form, files);
            body = std::move(mp.first);
            content_type = std::move(mp.second);
        } else if (raw_data.empty() && form.empty() && has_json) {
            body = json_payload.dump();
            content_type = "application/json";
        } else if (!form.empty()) {
            body = detail::form_encode(form);
            content_type = "application/x-www-form-urlencoded";
        } else if (!raw_data.empty()) {
            body = raw_data;
        }

        prepare_content_length();
        if (!content_type.empty() && !headers.contains("Content-Type")) {
            headers.set("Content-Type", content_type);
        }
    }

    void prepare_content_length() {
        if (!body.empty()) {
            std::ostringstream oss;
            oss << body.size();
            headers.set("Content-Length", oss.str());
        } else if (method != "GET" && method != "HEAD" && !headers.contains("Content-Length")) {
            headers.set("Content-Length", "0");
        }
    }

    void prepare_auth(const std::string& basic_user,
                      const std::string& basic_pass,
                      bool has_basic_auth) {
        std::string user = basic_user;
        std::string pass = basic_pass;
        bool use_basic = has_basic_auth;

        if (!use_basic && parsed_url.has_auth()) {
            user = parsed_url.username;
            pass = parsed_url.password;
            use_basic = true;
        }

        if (use_basic && !headers.contains("Authorization")) {
            headers.set("Authorization", "Basic " + detail::base64_encode(user + ":" + pass));
        }
        prepare_content_length();
    }
};

struct Request {
    std::string method = "GET";
    std::string url;
    QueryParams params;
    CaseInsensitiveMap headers;
    std::map<std::string, std::string> cookies;

    std::string data;
    FormFields form;
    Json json;
    bool has_json = false;
    std::vector<FormFile> files;

    std::string auth_user;
    std::string auth_pass;
    bool has_basic_auth = false;

    PreparedRequest prepare() const {
        PreparedRequest p;
        p.prepare(method, url, params, headers, data, form, json, has_json, files,
                  auth_user, auth_pass, has_basic_auth);
        return p;
    }
};

}  // namespace peregrinejet
