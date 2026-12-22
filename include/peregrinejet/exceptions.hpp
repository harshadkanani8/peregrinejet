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
// peregrinejet/exceptions.hpp
//
// Exception hierarchy for HTTP, connection, TLS, proxy, timeout, and decoding errors.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <stdexcept>
#include <string>

namespace peregrinejet {

// ============================================================================
// Exception Hierarchy
// ============================================================================

class RequestException : public std::runtime_error {
public:
    explicit RequestException(const std::string& msg,
                              int status_code = 0,
                              const std::string& url = "")
        : std::runtime_error(msg), status_code_(status_code), url_(url) {}

    virtual ~RequestException() noexcept {}

    int status_code() const { return status_code_; }
    const std::string& url() const { return url_; }

private:
    int status_code_;
    std::string url_;
};

class InvalidJSONError : public RequestException {
public:
    using RequestException::RequestException;
};

class JSONDecodeError : public InvalidJSONError {
public:
    explicit JSONDecodeError(const std::string& msg, size_t pos = 0)
        : InvalidJSONError(msg), pos_(pos) {}

    size_t pos() const { return pos_; }

private:
    size_t pos_;
};

class HTTPError : public RequestException {
public:
    using RequestException::RequestException;
};

class ConnectionError : public RequestException {
public:
    using RequestException::RequestException;
};

class ProxyError : public ConnectionError {
public:
    using ConnectionError::ConnectionError;
};

class SSLError : public ConnectionError {
public:
    using ConnectionError::ConnectionError;
};

class Timeout : public RequestException {
public:
    using RequestException::RequestException;
};

class ConnectTimeout : public Timeout {
public:
    using Timeout::Timeout;
};

class ReadTimeout : public Timeout {
public:
    using Timeout::Timeout;
};

class URLRequired : public RequestException {
public:
    using RequestException::RequestException;
};

class TooManyRedirects : public RequestException {
public:
    using RequestException::RequestException;
};

class MissingSchema : public RequestException {
public:
    using RequestException::RequestException;
};

class InvalidSchema : public RequestException {
public:
    using RequestException::RequestException;
};

class InvalidURL : public RequestException {
public:
    using RequestException::RequestException;
};

class InvalidProxyURL : public InvalidURL {
public:
    using InvalidURL::InvalidURL;
};

class InvalidHeader : public RequestException {
public:
    using RequestException::RequestException;
};

class ChunkedEncodingError : public RequestException {
public:
    using RequestException::RequestException;
};

class ContentDecodingError : public RequestException {
public:
    using RequestException::RequestException;
};

class StreamConsumedError : public RequestException {
public:
    using RequestException::RequestException;
};

class RetryError : public RequestException {
public:
    using RequestException::RequestException;
};

class UnrewindableBodyError : public RequestException {
public:
    using RequestException::RequestException;
};

}  // namespace peregrinejet
