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
// peregrinejet/compression.hpp
//
// Optional zlib decompression for gzip and deflate HTTP response bodies.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <string>

#include "common.hpp"
#include "exceptions.hpp"
#include "structures.hpp"

#ifdef PEREGRINEJET_HAS_ZLIB
#include <zlib.h>
#endif

namespace peregrinejet {
namespace compression {

inline bool has_zlib() {
#ifdef PEREGRINEJET_HAS_ZLIB
    return true;
#else
    return false;
#endif
}

inline std::string decompress_zlib(const std::string& input, int window_bits) {
#ifdef PEREGRINEJET_HAS_ZLIB
    if (input.empty()) return "";

    z_stream zs;
    zs.zalloc = Z_NULL;
    zs.zfree = Z_NULL;
    zs.opaque = Z_NULL;
    zs.avail_in = static_cast<uInt>(input.size());
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.data()));

    if (::inflateInit2(&zs, window_bits) != Z_OK) {
        throw ContentDecodingError("Failed to initialize zlib inflate");
    }

    std::string out;
    char buf[16384];
    int ret = Z_OK;
    do {
        zs.avail_out = sizeof(buf);
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        ret = ::inflate(&zs, 0);
        if (out.size() < zs.total_out) {
            out.append(buf, zs.total_out - out.size());
        }
    } while (ret == Z_OK);

    ::inflateEnd(&zs);

    if (ret != Z_STREAM_END) {
        throw ContentDecodingError("Failed to decompress HTTP response body");
    }
    return out;
#else
    (void)window_bits;
    return input;
#endif
}

inline std::string decompress_body(const CaseInsensitiveMap& headers, const std::string& body) {
    if (body.empty()) return body;
    std::string ce = detail::to_lower(detail::trim(headers.get("Content-Encoding")));
    if (ce.empty() || ce == "identity") return body;

#ifdef PEREGRINEJET_HAS_ZLIB
    if (ce == "gzip" || ce == "x-gzip") {
        return decompress_zlib(body, 15 + 16);
    }
    if (ce == "deflate") {
        try {
            return decompress_zlib(body, 15);  // zlib-wrapped deflate
        } catch (const ContentDecodingError&) {
            return decompress_zlib(body, -15);  // raw deflate fallback
        }
    }
#endif
    return body;
}

}  // namespace compression
}  // namespace peregrinejet
