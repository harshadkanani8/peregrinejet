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
// peregrinejet/session.hpp
//
// Stateful Session managing default headers, cookies, adapters, and redirects.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "adapter.hpp"
#include "auth.hpp"
#include "common.hpp"
#include "compression.hpp"
#include "cookies.hpp"
#include "env.hpp"
#include "exceptions.hpp"
#include "hooks.hpp"
#include "request.hpp"
#include "response.hpp"
#include "structures.hpp"
#include "url.hpp"

namespace peregrinejet {

class Session {
public:
    CaseInsensitiveMap headers;
    CookieJar cookies;
    QueryParams params;
    std::shared_ptr<AuthBase> auth;
    HookRegistry hooks;

    bool verify_ssl = true;
    std::string ca_bundle;
    std::string client_cert;
    std::string client_key;

    int max_redirects = 30;
    bool stream = false;
    bool trust_env = true;

    Session() {
        headers.set("User-Agent", "PeregrineJet/1.0.0");
        headers.set("Accept", "*/*");
        if (compression::has_zlib()) {
            headers.set("Accept-Encoding", "gzip, deflate");
        }
        headers.set("Connection", "keep-alive");

        auto default_adapter = std::make_shared<HTTPAdapter>();
        mount("https://", default_adapter);
        mount("http://", default_adapter);
    }

    ~Session() {
        close();
    }

    void mount(const std::string& prefix, std::shared_ptr<BaseAdapter> adapter) {
        std::string lower_prefix = detail::to_lower(prefix);
        for (size_t i = 0; i < adapters_.size(); ++i) {
            if (adapters_[i].first == lower_prefix) {
                adapters_[i].second = std::move(adapter);
                sort_adapters();
                return;
            }
        }
        adapters_.push_back(std::make_pair(lower_prefix, std::move(adapter)));
        sort_adapters();
    }

    std::shared_ptr<BaseAdapter> get_adapter(const std::string& url) const {
        std::string lower_url = detail::to_lower(url);
        for (size_t i = 0; i < adapters_.size(); ++i) {
            const std::string& prefix = adapters_[i].first;
            if (lower_url.compare(0, prefix.size(), prefix) == 0) {
                return adapters_[i].second;
            }
        }
        throw InvalidSchema("No connection adapters were found for '" + url + "'", 0, url);
    }

    void close() {
        for (size_t i = 0; i < adapters_.size(); ++i) {
            if (adapters_[i].second) {
                adapters_[i].second->close();
            }
        }
    }

    PreparedRequest prepare_request(const Request& req) const {
        // Merge headers: session defaults overridden by request headers
        CaseInsensitiveMap merged_headers = headers;
        for (const auto& kv : req.headers) {
            merged_headers.set(kv.first, kv.second);
        }

        // Merge query params: session params + request params
        QueryParams merged_params = params;
        merged_params.insert(merged_params.end(), req.params.begin(), req.params.end());

        // Merge cookies: session jar + per-request cookies
        CookieJar temp_jar = cookies;
        for (const auto& kv : req.cookies) {
            temp_jar.set(kv.first, kv.second);
        }

        PreparedRequest prep;
        prep.prepare_method(req.method);
        prep.prepare_url(req.url, merged_params);
        prep.prepare_headers(merged_headers);
        prep.prepare_cookies(temp_jar.cookie_header_for(prep.parsed_url));
        prep.prepare_body(req.data, req.form, req.json, req.has_json, req.files);

        if (req.has_basic_auth) {
            prep.prepare_auth(req.auth_user, req.auth_pass, true);
        } else if (auth && !prep.headers.contains("Authorization")) {
            auth->apply(prep);
            prep.prepare_content_length();
        } else if (trust_env && !prep.parsed_url.has_auth() && !prep.headers.contains("Authorization")) {
            std::string netrc_user, netrc_pass;
            if (env::get_netrc_auth(prep.parsed_url, netrc_user, netrc_pass)) {
                prep.prepare_auth(netrc_user, netrc_pass, true);
            } else {
                prep.prepare_auth("", "", false);
            }
        } else {
            prep.prepare_auth("", "", false);
        }

        return prep;
    }

    Response send(const PreparedRequest& prep, const RequestOptions& opts = RequestOptions()) {
        std::shared_ptr<BaseAdapter> adapter = get_adapter(prep.url);

        auto start = std::chrono::steady_clock::now();
        Response res = adapter->send(prep, opts);
        auto end = std::chrono::steady_clock::now();
        res.elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();

        // Auth challenge hook (e.g. HTTPDigestAuth 401 retry)
        if (auth) {
            auth->on_response(res, [&](PreparedRequest& retry_req) -> Response {
                auto retry_adapter = get_adapter(retry_req.url);
                return retry_adapter->send(retry_req, opts);
            });
        }

        // User response hooks
        hooks.dispatch_response(res);

        // Persist cookies from any hook-generated history and current response
        for (size_t i = 0; i < res.history.size(); ++i) {
            cookies.extract_from_response(res.history[i].request.parsed_url, res.history[i].raw_set_cookies);
        }
        cookies.extract_from_response(res.request.parsed_url, res.raw_set_cookies);

        // Resolve redirects (or populate res.next_request if allow_redirects == false)
        if (opts.allow_redirects) {
            res = resolve_redirects(std::move(res), opts);
        } else if (res.is_redirect()) {
            res.next_request = std::make_shared<PreparedRequest>(build_redirect_request(res));
        }

        if (!opts.stream) {
            res.text();  // Ensure content is loaded if stream_source was attached
        }
        return res;
    }

    Response request(const std::string& method,
                     const std::string& url,
                     const RequestOptions& opts = RequestOptions()) {
        Request req;
        req.method = method;
        req.url = url;
        req.params = opts.params;
        req.headers = opts.headers;
        req.cookies = opts.cookies;
        req.data = opts.data;
        req.form = opts.form;
        req.json = opts.json;
        req.has_json = opts.has_json;
        req.files = opts.files;
        req.auth_user = opts.auth_user;
        req.auth_pass = opts.auth_pass;
        req.has_basic_auth = opts.has_basic_auth;

        PreparedRequest prep = prepare_request(req);

        RequestOptions merged_opts = opts;
        if (merged_opts.ca_bundle.empty()) merged_opts.ca_bundle = ca_bundle;
        if (trust_env && merged_opts.ca_bundle.empty() && verify_ssl) {
            std::string env_ca = env::env_ca_bundle();
            if (!env_ca.empty()) merged_opts.ca_bundle = env_ca;
        }
        if (merged_opts.client_cert.empty()) merged_opts.client_cert = client_cert;
        if (merged_opts.client_key.empty()) merged_opts.client_key = client_key;
        if (!opts.verify_ssl) merged_opts.verify_ssl = false;
        else merged_opts.verify_ssl = verify_ssl;
        if (!opts.stream) merged_opts.stream = stream;
        merged_opts.proxies = env::resolve_proxies(prep.parsed_url, opts.proxies, trust_env);

        return send(prep, merged_opts);
    }

    Response get(const std::string& url, const RequestOptions& opts = RequestOptions()) {
        return request("GET", url, opts);
    }

    Response options(const std::string& url, const RequestOptions& opts = RequestOptions()) {
        return request("OPTIONS", url, opts);
    }

    Response head(const std::string& url, RequestOptions opts = RequestOptions()) {
        opts.allow_redirects = false;
        return request("HEAD", url, opts);
    }

    Response post(const std::string& url, const RequestOptions& opts = RequestOptions()) {
        return request("POST", url, opts);
    }

    Response post(const std::string& url, const Json& json_payload, RequestOptions opts = RequestOptions()) {
        opts.json = json_payload;
        opts.has_json = true;
        return request("POST", url, opts);
    }

    Response put(const std::string& url, const RequestOptions& opts = RequestOptions()) {
        return request("PUT", url, opts);
    }

    Response put(const std::string& url, const Json& json_payload, RequestOptions opts = RequestOptions()) {
        opts.json = json_payload;
        opts.has_json = true;
        return request("PUT", url, opts);
    }

    Response patch(const std::string& url, const RequestOptions& opts = RequestOptions()) {
        return request("PATCH", url, opts);
    }

    Response patch(const std::string& url, const Json& json_payload, RequestOptions opts = RequestOptions()) {
        opts.json = json_payload;
        opts.has_json = true;
        return request("PATCH", url, opts);
    }

    Response del(const std::string& url, const RequestOptions& opts = RequestOptions()) {
        return request("DELETE", url, opts);
    }

    static bool should_strip_auth(const Url& old_url, const Url& new_url) {
        if (old_url.host != new_url.host) return true;
        // Allow http -> https upgrade on standard ports
        if (old_url.scheme == "http" && (old_url.port == 0 || old_url.port == 80) &&
            new_url.scheme == "https" && (new_url.port == 0 || new_url.port == 443)) {
            return false;
        }
        if (old_url.scheme != new_url.scheme) return true;
        if (old_url.effective_port() != new_url.effective_port()) return true;
        return false;
    }

private:
    std::vector<std::pair<std::string, std::shared_ptr<BaseAdapter> > > adapters_;

    void sort_adapters() {
        std::sort(adapters_.begin(), adapters_.end(),
                  [](const std::pair<std::string, std::shared_ptr<BaseAdapter> >& a,
                     const std::pair<std::string, std::shared_ptr<BaseAdapter> >& b) {
                      return a.first.size() > b.first.size();
                  });
    }

    PreparedRequest build_redirect_request(const Response& resp) const {
        std::string location = resp.headers.get("location");
        Url next_url = resp.request.parsed_url.resolve_relative(location);
        PreparedRequest next_req = resp.request;
        next_req.parsed_url = next_url;
        next_req.url = next_url.to_string();

        if (resp.status_code == codes::see_other && next_req.method != "HEAD") {
            next_req.method = "GET";
        } else if (resp.status_code == codes::found && next_req.method != "HEAD") {
            next_req.method = "GET";
        } else if (resp.status_code == codes::moved_permanently && next_req.method == "POST") {
            next_req.method = "GET";
        }

        if (resp.status_code != codes::temporary_redirect &&
            resp.status_code != codes::permanent_redirect) {
            next_req.headers.erase("Content-Length");
            next_req.headers.erase("Content-Type");
            next_req.headers.erase("Transfer-Encoding");
            next_req.body.clear();
        }

        if (next_req.headers.contains("Authorization") &&
            should_strip_auth(resp.request.parsed_url, next_url)) {
            next_req.headers.erase("Authorization");
        }

        next_req.headers.erase("Cookie");
        std::string cookie_hdr = cookies.cookie_header_for(next_url);
        if (!cookie_hdr.empty()) {
            next_req.headers.set("Cookie", cookie_hdr);
        }
        return next_req;
    }

    Response resolve_redirects(Response resp, const RequestOptions& opts) {
        std::vector<Response> history = std::move(resp.history);
        while (resp.is_redirect()) {
            if (static_cast<int>(history.size()) >= max_redirects) {
                throw TooManyRedirects("Exceeded max redirects", resp.status_code, resp.url);
            }

            resp.text();   // Drain body so pooled socket can be released
            resp.close();

            PreparedRequest next_req = build_redirect_request(resp);
            history.push_back(std::move(resp));

            auto adapter = get_adapter(next_req.url);
            auto start = std::chrono::steady_clock::now();
            resp = adapter->send(next_req, opts);
            auto end = std::chrono::steady_clock::now();
            resp.elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();

            if (auth) {
                auth->on_response(resp, [&](PreparedRequest& retry_req) -> Response {
                    auto retry_adapter = get_adapter(retry_req.url);
                    return retry_adapter->send(retry_req, opts);
                });
            }

            hooks.dispatch_response(resp);
            cookies.extract_from_response(next_req.parsed_url, resp.raw_set_cookies);
        }

        resp.history = std::move(history);
        return resp;
    }
};

}  // namespace peregrinejet
