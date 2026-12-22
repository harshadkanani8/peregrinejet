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
// peregrinejet/wire.hpp
//
// Sans-I/O HTTP/1.1 request serializer and incremental chunked response parser.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "common.hpp"
#include "exceptions.hpp"
#include "request.hpp"
#include "response.hpp"
#include "structures.hpp"

namespace peregrinejet {
namespace wire {

// ============================================================================
// HTTP/1.1 Request Wire Serializer (Sans-I/O)
// ============================================================================
inline std::string serialize_request(const PreparedRequest& req,
                                     bool use_full_url_for_proxy = false) {
    std::ostringstream out;
    std::string target = use_full_url_for_proxy ? req.parsed_url.defrag_auth() : req.path_url();

    out << req.method << " " << target << " HTTP/1.1\r\n";

    // Ensure Host header is present
    if (!req.headers.contains("Host")) {
        out << "Host: " << req.parsed_url.host_port() << "\r\n";
    }

    for (const auto& kv : req.headers) {
        out << kv.first << ": " << kv.second << "\r\n";
    }

    out << "\r\n";
    if (!req.body.empty()) {
        out << req.body;
    }
    return out.str();
}

// ============================================================================
// Incremental HTTP/1.1 Response Parser (Sans-I/O)
// ============================================================================
class HttpResponseParser {
public:
    enum State {
        ParsingHeaders,
        ParsingBodyFixed,
        ParsingBodyChunkSize,
        ParsingBodyChunkData,
        ParsingBodyChunkCRLF,
        ParsingBodyChunkTrailers,
        ParsingBodyUntilEOF,
        Done
    };

    explicit HttpResponseParser(const std::string& request_method = "GET")
        : request_method_(detail::to_upper(request_method)),
          state_(ParsingHeaders),
          content_length_(0),
          body_bytes_read_(0),
          current_chunk_remaining_(0),
          chunked_(false),
          close_connection_(false) {}

    // Feed raw wire bytes into the parser. Returns number of bytes consumed.
    void feed(const char* data, size_t len) {
        if (len == 0 || state_ == Done) return;
        buffer_.append(data, len);
        advance();
    }

    void feed(const std::string& data) {
        feed(data.data(), data.size());
    }

    // Call when transport reaches EOF
    void finish_eof() {
        if (state_ == ParsingBodyUntilEOF) {
            state_ = Done;
        } else if (state_ == ParsingHeaders && !buffer_.empty()) {
            throw ConnectionError("Connection closed before HTTP headers completed");
        } else if (state_ == ParsingBodyFixed && body_bytes_read_ < content_length_) {
            throw ConnectionError("Connection closed before Content-Length bytes received");
        } else if (state_ == ParsingBodyChunkSize || state_ == ParsingBodyChunkData ||
                   state_ == ParsingBodyChunkCRLF || state_ == ParsingBodyChunkTrailers) {
            throw ChunkedEncodingError("Connection closed before chunked body completed");
        }
    }

    bool headers_complete() const { return state_ != ParsingHeaders; }
    bool is_done() const { return state_ == Done; }
    bool should_close_connection() const { return close_connection_ || state_ == ParsingBodyUntilEOF; }

    int status_code() const { return status_code_; }
    const std::string& reason() const { return reason_; }
    const CaseInsensitiveMap& headers() const { return headers_; }
    const std::vector<std::string>& raw_set_cookies() const { return raw_set_cookies_; }
    const std::string& body() const { return body_; }

    std::string take_decoded_body() {
        std::string out = std::move(body_);
        body_.clear();
        return out;
    }

    Response build_response(const PreparedRequest& req) const {
        Response res;
        res.status_code = status_code_;
        res.reason = reason_;
        res.url = req.url;
        res.headers = headers_;
        res.encoding = Response::encoding_from_headers(headers_);
        res.raw_set_cookies = raw_set_cookies_;
        res.body = body_;
        res.request = req;
        res.content_consumed = true;
        return res;
    }

private:
    std::string request_method_;
    State state_;
    std::string buffer_;

    int status_code_ = 0;
    std::string reason_;
    CaseInsensitiveMap headers_;
    std::vector<std::string> raw_set_cookies_;
    std::string body_;

    size_t content_length_;
    size_t body_bytes_read_;
    size_t current_chunk_remaining_;
    bool chunked_;
    bool close_connection_;

    void advance() {
        while (state_ != Done) {
            if (state_ == ParsingHeaders) {
                size_t hdr_end = buffer_.find("\r\n\r\n");
                if (hdr_end == std::string::npos) return;

                std::string head = buffer_.substr(0, hdr_end);
                buffer_.erase(0, hdr_end + 4);
                parse_head(head);
                determine_body_mode();
                continue;
            }

            if (state_ == ParsingBodyFixed) {
                size_t need = content_length_ - body_bytes_read_;
                size_t take = std::min(need, buffer_.size());
                if (take == 0) return;
                body_.append(buffer_, 0, take);
                buffer_.erase(0, take);
                body_bytes_read_ += take;
                if (body_bytes_read_ >= content_length_) {
                    state_ = Done;
                }
                continue;
            }

            if (state_ == ParsingBodyUntilEOF) {
                if (buffer_.empty()) return;
                body_.append(buffer_);
                buffer_.clear();
                return;
            }

            if (state_ == ParsingBodyChunkSize) {
                size_t line_end = buffer_.find("\r\n");
                if (line_end == std::string::npos) return;

                std::string line = buffer_.substr(0, line_end);
                buffer_.erase(0, line_end + 2);

                // Strip optional chunk extensions (;...)
                size_t semi = line.find(';');
                if (semi != std::string::npos) {
                    line = line.substr(0, semi);
                }
                line = detail::trim(line);
                if (line.empty()) {
                    throw ChunkedEncodingError("Empty chunk size line");
                }
                for (size_t i = 0; i < line.size(); ++i) {
                    if (!std::isxdigit(static_cast<unsigned char>(line[i]))) {
                        throw ChunkedEncodingError("Invalid hex chunk size: " + line);
                    }
                }
                unsigned long chunk_len = std::strtoul(line.c_str(), nullptr, 16);
                if (chunk_len == 0) {
                    state_ = ParsingBodyChunkTrailers;
                } else {
                    current_chunk_remaining_ = static_cast<size_t>(chunk_len);
                    state_ = ParsingBodyChunkData;
                }
                continue;
            }

            if (state_ == ParsingBodyChunkData) {
                size_t take = std::min(current_chunk_remaining_, buffer_.size());
                if (take == 0) return;
                body_.append(buffer_, 0, take);
                buffer_.erase(0, take);
                current_chunk_remaining_ -= take;
                if (current_chunk_remaining_ == 0) {
                    state_ = ParsingBodyChunkCRLF;
                }
                continue;
            }

            if (state_ == ParsingBodyChunkCRLF) {
                if (buffer_.size() < 2) return;
                if (buffer_[0] != '\r' || buffer_[1] != '\n') {
                    throw ChunkedEncodingError("Missing CRLF after chunk payload");
                }
                buffer_.erase(0, 2);
                state_ = ParsingBodyChunkSize;
                continue;
            }

            if (state_ == ParsingBodyChunkTrailers) {
                if (buffer_.compare(0, 2, "\r\n") == 0) {
                    buffer_.erase(0, 2);
                    state_ = Done;
                    continue;
                }
                size_t trailer_end = buffer_.find("\r\n\r\n");
                if (trailer_end == std::string::npos) return;
                buffer_.erase(0, trailer_end + 4);
                state_ = Done;
                continue;
            }
        }
    }

    void parse_head(const std::string& head) {
        size_t first_crlf = head.find("\r\n");
        std::string status_line = (first_crlf == std::string::npos) ? head : head.substr(0, first_crlf);

        // Status-Line = HTTP-Version SP Status-Code [SP Reason-Phrase]
        size_t sp1 = status_line.find(' ');
        if (sp1 == std::string::npos || status_line.compare(0, 5, "HTTP/") != 0) {
            throw ConnectionError("Malformed HTTP status line: " + status_line);
        }
        size_t sp2 = status_line.find(' ', sp1 + 1);
        std::string code_str = (sp2 == std::string::npos)
                                   ? status_line.substr(sp1 + 1)
                                   : status_line.substr(sp1 + 1, sp2 - (sp1 + 1));
        status_code_ = std::atoi(code_str.c_str());
        if (status_code_ < 100 || status_code_ > 999) {
            throw ConnectionError("Invalid HTTP status code in status line: " + status_line);
        }
        reason_ = (sp2 == std::string::npos) ? "" : detail::trim(status_line.substr(sp2 + 1));

        if (first_crlf == std::string::npos) return;

        size_t pos = first_crlf + 2;
        while (pos < head.size()) {
            size_t next = head.find("\r\n", pos);
            std::string line = (next == std::string::npos) ? head.substr(pos) : head.substr(pos, next - pos);
            pos = (next == std::string::npos) ? head.size() : next + 2;

            if (line.empty()) continue;
            size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string name = detail::trim(line.substr(0, colon));
            std::string val = detail::trim(line.substr(colon + 1));

            if (detail::to_lower(name) == "set-cookie") {
                raw_set_cookies_.push_back(val);
            }
            if (headers_.contains(name)) {
                headers_.set(name, headers_.get(name) + ", " + val);
            } else {
                headers_.set(name, val);
            }
        }
    }

    void determine_body_mode() {
        std::string conn_hdr = detail::to_lower(headers_.get("Connection"));
        if (conn_hdr.find("close") != std::string::npos) {
            close_connection_ = true;
        }

        // RFC 9112: HEAD, 1xx, 204, 304 have no body
        if (request_method_ == "HEAD" ||
            (status_code_ >= 100 && status_code_ < 200) ||
            status_code_ == 204 ||
            status_code_ == 304) {
            state_ = Done;
            return;
        }

        std::string te = detail::to_lower(headers_.get("Transfer-Encoding"));
        if (te.find("chunked") != std::string::npos) {
            chunked_ = true;
            state_ = ParsingBodyChunkSize;
            return;
        }

        if (headers_.contains("Content-Length")) {
            std::string cl_str = detail::trim(headers_.get("Content-Length"));
            content_length_ = static_cast<size_t>(std::strtoull(cl_str.c_str(), nullptr, 10));
            if (content_length_ == 0) {
                state_ = Done;
            } else {
                state_ = ParsingBodyFixed;
            }
            return;
        }

        state_ = ParsingBodyUntilEOF;
    }
};

}  // namespace wire
}  // namespace peregrinejet
