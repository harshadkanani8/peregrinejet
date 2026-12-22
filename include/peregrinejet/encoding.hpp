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
// peregrinejet/encoding.hpp
//
// Character-set transcoder converting Latin-1, Windows-1252, UTF-16, and UTF-32 to UTF-8.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>

#include "common.hpp"

namespace peregrinejet {
namespace encoding {

inline void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.append("\xEF\xBF\xBD");  // U+FFFD replacement char
    }
}

inline std::string latin1_to_utf8(const std::string& data) {
    std::string out;
    out.reserve(data.size());
    for (size_t i = 0; i < data.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(data[i]);
        append_utf8(out, c);
    }
    return out;
}

inline std::string cp1252_to_utf8(const std::string& data) {
    static const uint32_t kCp1252Map[32] = {
        0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
        0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178
    };
    std::string out;
    out.reserve(data.size());
    for (size_t i = 0; i < data.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(data[i]);
        if (c >= 0x80 && c <= 0x9F) {
            append_utf8(out, kCp1252Map[c - 0x80]);
        } else {
            append_utf8(out, c);
        }
    }
    return out;
}

inline std::string utf16_to_utf8(const std::string& data, bool big_endian, bool check_bom) {
    size_t pos = 0;
    if (check_bom && data.size() >= 2) {
        unsigned char b0 = static_cast<unsigned char>(data[0]);
        unsigned char b1 = static_cast<unsigned char>(data[1]);
        if (b0 == 0xFE && b1 == 0xFF) { big_endian = true; pos = 2; }
        else if (b0 == 0xFF && b1 == 0xFE) { big_endian = false; pos = 2; }
    }

    auto read_u16 = [&](size_t idx) -> uint16_t {
        unsigned char b0 = static_cast<unsigned char>(data[idx]);
        unsigned char b1 = static_cast<unsigned char>(data[idx + 1]);
        return big_endian ? static_cast<uint16_t>((b0 << 8) | b1)
                          : static_cast<uint16_t>((b1 << 8) | b0);
    };

    std::string out;
    out.reserve(data.size());
    while (pos + 1 < data.size()) {
        uint16_t u1 = read_u16(pos);
        pos += 2;
        if (u1 >= 0xD800 && u1 <= 0xDBFF && pos + 1 < data.size()) {
            uint16_t u2 = read_u16(pos);
            if (u2 >= 0xDC00 && u2 <= 0xDFFF) {
                pos += 2;
                uint32_t cp = 0x10000 + ((static_cast<uint32_t>(u1 - 0xD800) << 10) | (u2 - 0xDC00));
                append_utf8(out, cp);
                continue;
            }
            append_utf8(out, 0xFFFD);
        } else if (u1 >= 0xDC00 && u1 <= 0xDFFF) {
            append_utf8(out, 0xFFFD);
        } else {
            append_utf8(out, u1);
        }
    }
    return out;
}

inline std::string utf32_to_utf8(const std::string& data, bool big_endian, bool check_bom) {
    size_t pos = 0;
    if (check_bom && data.size() >= 4) {
        unsigned char b0 = static_cast<unsigned char>(data[0]);
        unsigned char b1 = static_cast<unsigned char>(data[1]);
        unsigned char b2 = static_cast<unsigned char>(data[2]);
        unsigned char b3 = static_cast<unsigned char>(data[3]);
        if (b0 == 0x00 && b1 == 0x00 && b2 == 0xFE && b3 == 0xFF) { big_endian = true; pos = 4; }
        else if (b0 == 0xFF && b1 == 0xFE && b2 == 0x00 && b3 == 0x00) { big_endian = false; pos = 4; }
    }

    std::string out;
    out.reserve(data.size() / 2);
    while (pos + 3 < data.size()) {
        uint32_t b0 = static_cast<unsigned char>(data[pos]);
        uint32_t b1 = static_cast<unsigned char>(data[pos + 1]);
        uint32_t b2 = static_cast<unsigned char>(data[pos + 2]);
        uint32_t b3 = static_cast<unsigned char>(data[pos + 3]);
        pos += 4;
        uint32_t cp = big_endian ? ((b0 << 24) | (b1 << 16) | (b2 << 8) | b3)
                                 : ((b3 << 24) | (b2 << 16) | (b1 << 8) | b0);
        append_utf8(out, cp);
    }
    return out;
}

// Converts raw bytes in `charset` to UTF-8
inline std::string to_utf8(const std::string& data, const std::string& charset) {
    if (data.empty()) return data;
    std::string cs = detail::to_lower(detail::trim(charset));
    if (cs.empty() || cs == "utf-8" || cs == "utf8") {
        return data;
    }
    if (cs == "utf-8-sig") {
        if (data.size() >= 3 &&
            static_cast<unsigned char>(data[0]) == 0xEF &&
            static_cast<unsigned char>(data[1]) == 0xBB &&
            static_cast<unsigned char>(data[2]) == 0xBF) {
            return data.substr(3);
        }
        return data;
    }
    if (cs == "iso-8859-1" || cs == "latin1" || cs == "latin-1" || cs == "iso8859-1") {
        return latin1_to_utf8(data);
    }
    if (cs == "windows-1252" || cs == "cp1252") {
        return cp1252_to_utf8(data);
    }
    if (cs == "ascii" || cs == "us-ascii") {
        std::string out;
        out.reserve(data.size());
        for (size_t i = 0; i < data.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(data[i]);
            if (c < 0x80) out.push_back(static_cast<char>(c));
            else out.append("\xEF\xBF\xBD");
        }
        return out;
    }
    if (cs == "utf-16" || cs == "utf16") return utf16_to_utf8(data, false, true);
    if (cs == "utf-16-be" || cs == "utf-16be") return utf16_to_utf8(data, true, true);
    if (cs == "utf-16-le" || cs == "utf-16le") return utf16_to_utf8(data, false, true);
    if (cs == "utf-32" || cs == "utf32") return utf32_to_utf8(data, false, true);
    if (cs == "utf-32-be" || cs == "utf-32be") return utf32_to_utf8(data, true, true);
    if (cs == "utf-32-le" || cs == "utf-32le") return utf32_to_utf8(data, false, true);
    return data;
}

}  // namespace encoding
}  // namespace peregrinejet
