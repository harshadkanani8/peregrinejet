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
// peregrinejet/hooks.hpp
//
// Response callback hook registry for inspecting or modifying received responses.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "response.hpp"

namespace peregrinejet {

using ResponseHook = std::function<void(Response&)>;

class HookRegistry {
public:
    void on_response(ResponseHook hook) {
        if (hook) {
            response_hooks_.push_back(std::move(hook));
        }
    }

    void dispatch_response(Response& res) const {
        for (size_t i = 0; i < response_hooks_.size(); ++i) {
            response_hooks_[i](res);
        }
    }

    bool empty() const { return response_hooks_.empty(); }
    void clear() { response_hooks_.clear(); }

    const std::vector<ResponseHook>& response_hooks() const { return response_hooks_; }

    static HookRegistry merge(const HookRegistry& session_hooks,
                              const HookRegistry& request_hooks) {
        HookRegistry merged = session_hooks;
        for (size_t i = 0; i < request_hooks.response_hooks_.size(); ++i) {
            merged.on_response(request_hooks.response_hooks_[i]);
        }
        return merged;
    }

private:
    std::vector<ResponseHook> response_hooks_;
};

}  // namespace peregrinejet
