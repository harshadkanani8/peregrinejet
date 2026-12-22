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
// peregrinejet/peregrinejet.hpp
//
// Master header providing version macros and including all client modules.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#define PEREGRINEJET_VERSION_MAJOR 1
#define PEREGRINEJET_VERSION_MINOR 0
#define PEREGRINEJET_VERSION_PATCH 0
#define PEREGRINEJET_VERSION "1.0.0"

// Phase 1: Core Primitives & Sans-I/O Foundation
#include "common.hpp"
#include "structures.hpp"
#include "exceptions.hpp"
#include "json.hpp"
#include "url.hpp"
#include "compression.hpp"
#include "encoding.hpp"
#include "env.hpp"

// Phase 2: Sans-I/O HTTP Models & Wire Codec
#include "multipart.hpp"
#include "request.hpp"
#include "response.hpp"
#include "wire.hpp"

// Phase 3: Cookies, Hooks & Authentication
#include "cookies.hpp"
#include "hooks.hpp"
#include "auth.hpp"

// Phase 4: Transport, TLS & Connection Pooling
#include "connection.hpp"
#include "pool.hpp"
#include "adapter.hpp"

// Phase 5: Session, Redirects & Top-Level API
#include "session.hpp"
#include "api.hpp"

namespace peregrinejet {

inline const char* version() {
    return PEREGRINEJET_VERSION;
}

}  // namespace peregrinejet

namespace pj = peregrinejet;
