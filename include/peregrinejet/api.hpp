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
// peregrinejet/api.hpp
//
// Top-level stateless HTTP functions (get, post, put, patch, del, head, options, request).
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <string>

#include "json.hpp"
#include "request.hpp"
#include "response.hpp"
#include "session.hpp"

namespace peregrinejet {

inline Response request(const std::string& method,
                        const std::string& url,
                        const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.request(method, url, opts);
}

inline Response get(const std::string& url,
                    const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.get(url, opts);
}

inline Response options(const std::string& url,
                        const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.options(url, opts);
}

inline Response head(const std::string& url,
                     const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.head(url, opts);
}

inline Response post(const std::string& url,
                     const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.post(url, opts);
}

inline Response post(const std::string& url,
                     const Json& json_payload,
                     const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.post(url, json_payload, opts);
}

inline Response put(const std::string& url,
                    const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.put(url, opts);
}

inline Response put(const std::string& url,
                    const Json& json_payload,
                    const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.put(url, json_payload, opts);
}

inline Response patch(const std::string& url,
                      const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.patch(url, opts);
}

inline Response patch(const std::string& url,
                      const Json& json_payload,
                      const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.patch(url, json_payload, opts);
}

inline Response del(const std::string& url,
                    const RequestOptions& opts = RequestOptions()) {
    Session s;
    return s.del(url, opts);
}

}  // namespace peregrinejet
