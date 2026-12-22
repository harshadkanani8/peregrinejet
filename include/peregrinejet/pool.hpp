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
// peregrinejet/pool.hpp
//
// Thread-safe keep-alive connection pool keyed by target and TLS settings.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>

#include "connection.hpp"

namespace peregrinejet {

struct PoolKey {
    std::string scheme;
    std::string host;
    int port = 80;
    bool verify_ssl = true;
    std::string ca_bundle;
    std::string client_cert;
    std::string client_key;

    bool operator<(const PoolKey& o) const {
        return std::tie(scheme, host, port, verify_ssl, ca_bundle, client_cert, client_key) <
               std::tie(o.scheme, o.host, o.port, o.verify_ssl, o.ca_bundle, o.client_cert, o.client_key);
    }
};

class ConnectionPool {
public:
    explicit ConnectionPool(size_t max_pools = 10, size_t maxsize_per_pool = 10)
        : max_pools_(max_pools), maxsize_per_pool_(maxsize_per_pool) {}

    ~ConnectionPool() {
        clear();
    }

    std::shared_ptr<ByteStream> borrow(const PoolKey& key) {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = pools_.find(key);
        if (it == pools_.end()) return nullptr;

        auto& q = it->second;
        while (!q.empty()) {
            auto conn = q.back();
            q.pop_back();
            if (conn && conn->is_alive()) {
                return conn;
            }
            if (conn) conn->close();
        }
        return nullptr;
    }

    void put(const PoolKey& key, std::shared_ptr<ByteStream> conn) {
        if (!conn) return;
        if (!conn->is_alive()) {
            conn->close();
            return;
        }
        std::lock_guard<std::mutex> lock(mu_);
        if (pools_.find(key) == pools_.end() && pools_.size() >= max_pools_) {
            // Evict oldest bucket if max_pools_ reached
            auto oldest = pools_.begin();
            for (auto& c : oldest->second) {
                if (c) c->close();
            }
            pools_.erase(oldest);
        }
        auto& q = pools_[key];
        if (q.size() >= maxsize_per_pool_) {
            conn->close();
            return;
        }
        q.push_back(std::move(conn));
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : pools_) {
            for (auto& conn : kv.second) {
                if (conn) conn->close();
            }
        }
        pools_.clear();
    }

    size_t idle_count(const PoolKey& key) const {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = pools_.find(key);
        return (it == pools_.end()) ? 0 : it->second.size();
    }

private:
    size_t max_pools_;
    size_t maxsize_per_pool_;
    mutable std::mutex mu_;
    std::map<PoolKey, std::deque<std::shared_ptr<ByteStream> > > pools_;
};

}  // namespace peregrinejet
