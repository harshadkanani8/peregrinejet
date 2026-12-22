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
// peregrinejet/response.hpp
//
// Response container, encoding/link helpers, JSON decoding, and streaming iterators.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "common.hpp"
#include "compression.hpp"
#include "encoding.hpp"
#include "exceptions.hpp"
#include "json.hpp"
#include "request.hpp"
#include "structures.hpp"

namespace peregrinejet {

// Abstract stream source used when Response is opened with stream=true
class StreamSource {
public:
    virtual ~StreamSource() = default;
    // Returns bytes read (0 on EOF), or throws on transport error
    virtual size_t read_chunk(char* buf, size_t max_len) = 0;
    virtual void close() = 0;
};

class Response {
public:
    int status_code = 0;
    std::string reason;
    std::string url;
    CaseInsensitiveMap headers;
    std::vector<std::string> raw_set_cookies;
    std::string body;
    std::string encoding;
    double elapsed_ms = 0.0;

    PreparedRequest request;
    std::vector<Response> history;
    std::shared_ptr<PreparedRequest> next_request;

    std::shared_ptr<StreamSource> stream_source;
    bool content_consumed = false;

    const PreparedRequest* next() const { return next_request.get(); }

    // Parses Content-Type charset header parameter
    static std::string encoding_from_headers(const CaseInsensitiveMap& hdrs) {
        std::string ct = hdrs.get("content-type");
        if (ct.empty()) return "";

        std::string low = detail::to_lower(ct);
        size_t pos = low.find("charset=");
        if (pos != std::string::npos) {
            std::string cs = detail::trim(ct.substr(pos + 8));
            size_t semi = cs.find(';');
            if (semi != std::string::npos) cs = detail::trim(cs.substr(0, semi));
            if (cs.size() >= 2 && ((cs.front() == '"' && cs.back() == '"') ||
                                    (cs.front() == '\'' && cs.back() == '\''))) {
                cs = cs.substr(1, cs.size() - 2);
            }
            return cs;
        }
        if (low.find("text/") != std::string::npos) return "ISO-8859-1";
        if (low.find("application/json") != std::string::npos) return "utf-8";
        return "";
    }

    // Detects UTF-8/UTF-16/UTF-32 encoding from JSON byte patterns and BOM
    static std::string guess_json_utf(const std::string& data) {
        if (data.size() >= 4) {
            unsigned char b0 = static_cast<unsigned char>(data[0]);
            unsigned char b1 = static_cast<unsigned char>(data[1]);
            unsigned char b2 = static_cast<unsigned char>(data[2]);
            unsigned char b3 = static_cast<unsigned char>(data[3]);
            if ((b0 == 0xFF && b1 == 0xFE && b2 == 0x00 && b3 == 0x00) ||
                (b0 == 0x00 && b1 == 0x00 && b2 == 0xFE && b3 == 0xFF)) {
                return "utf-32";
            }
            if (b0 == 0xEF && b1 == 0xBB && b2 == 0xBF) return "utf-8-sig";
            if ((b0 == 0xFF && b1 == 0xFE) || (b0 == 0xFE && b1 == 0xFF)) return "utf-16";

            int nulls = (b0 == 0) + (b1 == 0) + (b2 == 0) + (b3 == 0);
            if (nulls == 0) return "utf-8";
            if (nulls == 2) {
                if (b0 == 0 && b2 == 0) return "utf-16-be";
                if (b1 == 0 && b3 == 0) return "utf-16-le";
            }
            if (nulls == 3) {
                if (b0 == 0 && b1 == 0 && b2 == 0) return "utf-32-be";
                if (b1 == 0 && b2 == 0 && b3 == 0) return "utf-32-le";
            }
            return "";
        }
        return "utf-8";
    }

    // Parses RFC 8288 Link header into relation -> attributes map
    std::map<std::string, std::map<std::string, std::string> > links() const {
        std::map<std::string, std::map<std::string, std::string> > resolved;
        std::string hdr = headers.get("link");
        if (hdr.empty()) return resolved;

        size_t pos = 0;
        while (pos < hdr.size()) {
            size_t lt = hdr.find('<', pos);
            if (lt == std::string::npos) break;
            size_t gt = hdr.find('>', lt + 1);
            if (gt == std::string::npos) break;

            std::map<std::string, std::string> item;
            item["url"] = detail::trim(hdr.substr(lt + 1, gt - lt - 1));

            size_t next_lt = hdr.find('<', gt + 1);
            std::string params = (next_lt == std::string::npos)
                                     ? hdr.substr(gt + 1)
                                     : hdr.substr(gt + 1, next_lt - (gt + 1));

            size_t ppos = 0;
            while (ppos < params.size()) {
                size_t semi = params.find(';', ppos);
                std::string tok = (semi == std::string::npos)
                                      ? params.substr(ppos)
                                      : params.substr(ppos, semi - ppos);
                ppos = (semi == std::string::npos) ? params.size() : semi + 1;
                size_t eq = tok.find('=');
                if (eq != std::string::npos) {
                    std::string k = detail::trim(tok.substr(0, eq));
                    std::string v = detail::trim(tok.substr(eq + 1));
                    while (!v.empty() && v.back() == ',') {
                        v.pop_back();
                        v = detail::trim(v);
                    }
                    if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') ||
                                          (v.front() == '\'' && v.back() == '\''))) {
                        v = v.substr(1, v.size() - 2);
                    }
                    item[k] = v;
                }
            }

            std::string key = item.count("rel") ? item["rel"] : item["url"];
            if (!key.empty()) resolved[key] = item;
            pos = (next_lt == std::string::npos) ? hdr.size() : next_lt;
        }
        return resolved;
    }

    bool ok() const {
        return status_code >= 200 && status_code < 400;
    }

    bool is_redirect() const {
        return headers.contains("location") && codes::is_redirect_status(status_code);
    }

    bool is_permanent_redirect() const {
        return headers.contains("location") &&
               (status_code == codes::moved_permanently || status_code == codes::permanent_redirect);
    }

    void raise_for_status() const {
        if (status_code >= 400 && status_code < 500) {
            std::ostringstream oss;
            oss << status_code << " Client Error: " << reason << " for url: " << url;
            throw HTTPError(oss.str(), status_code, url);
        }
        if (status_code >= 500 && status_code < 600) {
            std::ostringstream oss;
            oss << status_code << " Server Error: " << reason << " for url: " << url;
            throw HTTPError(oss.str(), status_code, url);
        }
    }

    const std::string& text() {
        ensure_content_loaded();
        if (!encoding.empty() &&
            detail::to_lower(encoding) != "utf-8" &&
            detail::to_lower(encoding) != "utf8") {
            decoded_text_ = encoding::to_utf8(body, encoding);
            return decoded_text_;
        }
        return body;
    }

    Json json() {
        ensure_content_loaded();
        std::string utf8 = encoding.empty()
                               ? encoding::to_utf8(body, guess_json_utf(body))
                               : encoding::to_utf8(body, encoding);
        return Json::parse(utf8);
    }

    void iter_content(size_t chunk_size, const std::function<bool(const std::string&)>& cb) {
        if (chunk_size == 0) chunk_size = 8192;

        if (stream_source) {
            if (content_consumed) {
                throw StreamConsumedError("The content for this response was already consumed");
            }
            std::vector<char> buf(chunk_size);
            while (true) {
                size_t n = stream_source->read_chunk(buf.data(), buf.size());
                if (n == 0) break;
                if (!cb(std::string(buf.data(), n))) break;
            }
            content_consumed = true;
            stream_source->close();
            stream_source.reset();
            return;
        }

        // Buffered content: slice into chunk_size pieces
        for (size_t pos = 0; pos < body.size(); pos += chunk_size) {
            size_t len = std::min(chunk_size, body.size() - pos);
            if (!cb(body.substr(pos, len))) break;
        }
        content_consumed = true;
    }

    void iter_lines(const std::function<bool(const std::string&)>& cb, size_t chunk_size = 512) {
        std::string pending;
        bool stopped = false;

        iter_content(chunk_size, [&](const std::string& chunk) -> bool {
            pending += chunk;
            size_t start = 0;
            while (true) {
                size_t nl = pending.find('\n', start);
                if (nl == std::string::npos) break;
                std::string line = pending.substr(start, nl - start);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (!cb(line)) {
                    stopped = true;
                    return false;
                }
                start = nl + 1;
            }
            pending.erase(0, start);
            return true;
        });

        if (!stopped && !pending.empty()) {
            if (pending.back() == '\r') pending.pop_back();
            cb(pending);
        }
    }

    void close() {
        if (stream_source) {
            stream_source->close();
            stream_source.reset();
        }
    }

private:
    std::string decoded_text_;

    void ensure_content_loaded() {
        if (stream_source && !content_consumed) {
            std::string collected;
            iter_content(8192, [&](const std::string& chunk) -> bool {
                collected += chunk;
                return true;
            });
            body = compression::decompress_body(headers, collected);
        }
        content_consumed = true;
    }
};

}  // namespace peregrinejet
