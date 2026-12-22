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
// peregrinejet/multipart.hpp
//
// RFC 7578 multipart/form-data encoder and form file helpers for uploads.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <cstdint>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "exceptions.hpp"

namespace peregrinejet {

struct FormFile {
    std::string field_name;
    std::string filename;
    std::string content_type = "application/octet-stream";
    std::string data;

    static FormFile from_bytes(const std::string& field_name,
                               const std::string& filename,
                               const std::string& data,
                               const std::string& content_type = "application/octet-stream") {
        FormFile f;
        f.field_name = field_name;
        f.filename = filename;
        f.data = data;
        f.content_type = content_type;
        return f;
    }

    static FormFile from_disk(const std::string& field_name,
                              const std::string& file_path,
                              const std::string& content_type = "application/octet-stream") {
        std::ifstream in(file_path, std::ios::binary);
        if (!in) {
            throw RequestException("Unable to open file for multipart upload: " + file_path);
        }
        std::ostringstream ss;
        ss << in.rdbuf();

        std::string fname = file_path;
        size_t slash = fname.find_last_of("/\\");
        if (slash != std::string::npos) {
            fname = fname.substr(slash + 1);
        }

        return from_bytes(field_name, fname, ss.str(), content_type);
    }
};

class MultipartEncoder {
public:
    static std::string generate_boundary() {
        static const char kHex[] = "0123456789abcdef";
        std::random_device rd;
        std::mt19937_64 gen(rd());
        uint64_t r1 = gen();
        uint64_t r2 = gen();

        std::string b = "----PeregrineJetBoundary";
        for (int i = 0; i < 16; ++i) {
            b.push_back(kHex[(r1 >> (i * 4)) & 0xF]);
        }
        for (int i = 0; i < 8; ++i) {
            b.push_back(kHex[(r2 >> (i * 4)) & 0xF]);
        }
        return b;
    }

    static std::pair<std::string, std::string> encode(
        const std::vector<std::pair<std::string, std::string> >& fields,
        const std::vector<FormFile>& files,
        const std::string& explicit_boundary = "") {
        std::string boundary = explicit_boundary.empty() ? generate_boundary() : explicit_boundary;
        std::string body;

        for (size_t i = 0; i < fields.size(); ++i) {
            body += "--" + boundary + "\r\n";
            body += "Content-Disposition: form-data; name=\"" + sanitize_param(fields[i].first) + "\"\r\n\r\n";
            body += fields[i].second + "\r\n";
        }

        for (size_t i = 0; i < files.size(); ++i) {
            const FormFile& f = files[i];
            body += "--" + boundary + "\r\n";
            body += "Content-Disposition: form-data; name=\"" + sanitize_param(f.field_name) + "\"";
            if (!f.filename.empty()) {
                body += "; filename=\"" + sanitize_param(f.filename) + "\"";
            }
            body += "\r\n";
            if (!f.content_type.empty()) {
                body += "Content-Type: " + f.content_type + "\r\n";
            }
            body += "\r\n";
            body += f.data + "\r\n";
        }

        body += "--" + boundary + "--\r\n";
        std::string content_type = "multipart/form-data; boundary=" + boundary;
        return std::make_pair(body, content_type);
    }

private:
    static std::string sanitize_param(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            char c = s[i];
            if (c == '"' || c == '\r' || c == '\n') continue;
            out.push_back(c);
        }
        return out;
    }
};

}  // namespace peregrinejet
