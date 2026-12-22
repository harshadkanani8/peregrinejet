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
// peregrinejet/json.hpp
//
// Self-contained recursive-descent JSON AST parser and serializer.
// Part of the PeregrineJet C++ HTTP Client Library.
// ============================================================================
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "exceptions.hpp"

namespace peregrinejet {

class Json {
public:
    enum Type {
        Null,
        Bool,
        Int,
        Double,
        String,
        Array,
        Object
    };

    using ArrayType = std::vector<Json>;
    using ObjectType = std::map<std::string, Json>;

    Json() : type_(Null), bool_val_(false), int_val_(0), double_val_(0.0) {}
    Json(std::nullptr_t) : type_(Null), bool_val_(false), int_val_(0), double_val_(0.0) {}
    Json(bool b) : type_(Bool), bool_val_(b), int_val_(0), double_val_(0.0) {}
    Json(int v) : type_(Int), bool_val_(false), int_val_(v), double_val_(static_cast<double>(v)) {}
    Json(int64_t v) : type_(Int), bool_val_(false), int_val_(v), double_val_(static_cast<double>(v)) {}
    Json(double v) : type_(Double), bool_val_(false), int_val_(0), double_val_(v) {
        if (std::isnan(v) || std::isinf(v)) {
            throw InvalidJSONError("Out of range float values are not JSON compliant");
        }
    }
    Json(const char* s) : type_(String), bool_val_(false), int_val_(0), double_val_(0.0), str_val_(s ? s : "") {}
    Json(const std::string& s) : type_(String), bool_val_(false), int_val_(0), double_val_(0.0), str_val_(s) {}
    Json(std::string&& s) : type_(String), bool_val_(false), int_val_(0), double_val_(0.0), str_val_(std::move(s)) {}
    Json(const ArrayType& arr) : type_(Array), bool_val_(false), int_val_(0), double_val_(0.0), arr_val_(arr) {}
    Json(ArrayType&& arr) : type_(Array), bool_val_(false), int_val_(0), double_val_(0.0), arr_val_(std::move(arr)) {}
    Json(const ObjectType& obj) : type_(Object), bool_val_(false), int_val_(0), double_val_(0.0), obj_val_(obj) {}
    Json(ObjectType&& obj) : type_(Object), bool_val_(false), int_val_(0), double_val_(0.0), obj_val_(std::move(obj)) {}

    static Json array() { return Json(ArrayType()); }
    static Json object() { return Json(ObjectType()); }

    Type type() const { return type_; }
    bool is_null() const { return type_ == Null; }
    bool is_bool() const { return type_ == Bool; }
    bool is_int() const { return type_ == Int; }
    bool is_number() const { return type_ == Int || type_ == Double; }
    bool is_string() const { return type_ == String; }
    bool is_array() const { return type_ == Array; }
    bool is_object() const { return type_ == Object; }

    bool as_bool(bool def = false) const { return is_bool() ? bool_val_ : def; }
    int as_int(int def = 0) const {
        if (type_ == Int) return static_cast<int>(int_val_);
        if (type_ == Double) return static_cast<int>(double_val_);
        return def;
    }
    int64_t as_int64(int64_t def = 0) const {
        if (type_ == Int) return int_val_;
        if (type_ == Double) return static_cast<int64_t>(double_val_);
        return def;
    }
    double as_double(double def = 0.0) const {
        if (type_ == Double) return double_val_;
        if (type_ == Int) return static_cast<double>(int_val_);
        return def;
    }
    const std::string& as_string() const {
        static const std::string empty;
        return is_string() ? str_val_ : empty;
    }
    const ArrayType& as_array() const {
        static const ArrayType empty;
        return is_array() ? arr_val_ : empty;
    }
    const ObjectType& as_object() const {
        static const ObjectType empty;
        return is_object() ? obj_val_ : empty;
    }

    size_t size() const {
        if (type_ == Array) return arr_val_.size();
        if (type_ == Object) return obj_val_.size();
        return 0;
    }

    bool empty() const {
        if (type_ == Null) return true;
        if (type_ == String) return str_val_.empty();
        if (type_ == Array) return arr_val_.empty();
        if (type_ == Object) return obj_val_.empty();
        return false;
    }

    bool contains(const std::string& key) const {
        if (type_ != Object) return false;
        return obj_val_.find(key) != obj_val_.end();
    }

    Json& operator[](const std::string& key) {
        if (type_ == Null) {
            type_ = Object;
        }
        return obj_val_[key];
    }

    const Json& operator[](const std::string& key) const {
        static const Json null_json;
        if (type_ != Object) return null_json;
        auto it = obj_val_.find(key);
        return (it != obj_val_.end()) ? it->second : null_json;
    }

    Json& operator[](size_t idx) {
        return arr_val_.at(idx);
    }

    const Json& operator[](size_t idx) const {
        return arr_val_.at(idx);
    }

    void push_back(const Json& val) {
        if (type_ == Null) {
            type_ = Array;
        }
        arr_val_.push_back(val);
    }

    void push_back(Json&& val) {
        if (type_ == Null) {
            type_ = Array;
        }
        arr_val_.push_back(std::move(val));
    }

    std::string dump(int indent = -1) const {
        std::ostringstream out;
        dump_impl(out, indent, 0);
        return out.str();
    }

    static Json parse(const std::string& input) {
        Parser p(input);
        Json val = p.parse_value();
        p.skip_ws();
        if (p.pos() != input.size()) {
            throw JSONDecodeError("Unexpected trailing characters in JSON", p.pos());
        }
        return val;
    }

    bool operator==(const Json& other) const {
        if (type_ != other.type_) return false;
        switch (type_) {
            case Null: return true;
            case Bool: return bool_val_ == other.bool_val_;
            case Int: return int_val_ == other.int_val_;
            case Double: return double_val_ == other.double_val_;
            case String: return str_val_ == other.str_val_;
            case Array: return arr_val_ == other.arr_val_;
            case Object: return obj_val_ == other.obj_val_;
        }
        return false;
    }

    bool operator!=(const Json& other) const { return !(*this == other); }

private:
    Type type_;
    bool bool_val_;
    int64_t int_val_;
    double double_val_;
    std::string str_val_;
    ArrayType arr_val_;
    ObjectType obj_val_;

    static void dump_string(std::ostringstream& out, const std::string& s) {
        out << '"';
        for (size_t i = 0; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            switch (c) {
                case '"': out << "\\\""; break;
                case '\\': out << "\\\\"; break;
                case '\b': out << "\\b"; break;
                case '\f': out << "\\f"; break;
                case '\n': out << "\\n"; break;
                case '\r': out << "\\r"; break;
                case '\t': out << "\\t"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                        out << buf;
                    } else {
                        out << static_cast<char>(c);
                    }
            }
        }
        out << '"';
    }

    void dump_impl(std::ostringstream& out, int indent, int depth) const {
        switch (type_) {
            case Null:
                out << "null";
                break;
            case Bool:
                out << (bool_val_ ? "true" : "false");
                break;
            case Int:
                out << int_val_;
                break;
            case Double: {
                std::ostringstream num;
                num << double_val_;
                std::string s = num.str();
                if (s.find('.') == std::string::npos && s.find('e') == std::string::npos && s.find('E') == std::string::npos) {
                    s += ".0";
                }
                out << s;
                break;
            }
            case String:
                dump_string(out, str_val_);
                break;
            case Array:
                if (arr_val_.empty()) {
                    out << "[]";
                    break;
                }
                out << '[';
                for (size_t i = 0; i < arr_val_.size(); ++i) {
                    if (i > 0) out << ',';
                    if (indent >= 0) {
                        out << '\n' << std::string(static_cast<size_t>((depth + 1) * indent), ' ');
                    }
                    arr_val_[i].dump_impl(out, indent, depth + 1);
                }
                if (indent >= 0) {
                    out << '\n' << std::string(static_cast<size_t>(depth * indent), ' ');
                }
                out << ']';
                break;
            case Object:
                if (obj_val_.empty()) {
                    out << "{}";
                    break;
                }
                out << '{';
                size_t idx = 0;
                for (const auto& kv : obj_val_) {
                    if (idx++ > 0) out << ',';
                    if (indent >= 0) {
                        out << '\n' << std::string(static_cast<size_t>((depth + 1) * indent), ' ');
                    }
                    dump_string(out, kv.first);
                    out << (indent >= 0 ? ": " : ":");
                    kv.second.dump_impl(out, indent, depth + 1);
                }
                if (indent >= 0) {
                    out << '\n' << std::string(static_cast<size_t>(depth * indent), ' ');
                }
                out << '}';
                break;
        }
    }

    class Parser {
    public:
        explicit Parser(const std::string& src) : src_(src), pos_(0) {}

        size_t pos() const { return pos_; }

        void skip_ws() {
            while (pos_ < src_.size() &&
                   (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\r' || src_[pos_] == '\n')) {
                ++pos_;
            }
        }

        Json parse_value() {
            skip_ws();
            if (pos_ >= src_.size()) {
                throw JSONDecodeError("Unexpected end of JSON input", pos_);
            }
            char c = src_[pos_];
            if (c == 'n') return parse_null();
            if (c == 't' || c == 'f') return parse_bool();
            if (c == '"') return Json(parse_string());
            if (c == '[') return parse_array();
            if (c == '{') return parse_object();
            if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
            throw JSONDecodeError(std::string("Unexpected character '") + c + "' in JSON", pos_);
        }

    private:
        const std::string& src_;
        size_t pos_;

        char next_char() {
            if (pos_ >= src_.size()) {
                throw JSONDecodeError("Unexpected end of JSON input", pos_);
            }
            return src_[pos_++];
        }

        Json parse_null() {
            if (src_.compare(pos_, 4, "null") == 0) {
                pos_ += 4;
                return Json(nullptr);
            }
            throw JSONDecodeError("Invalid literal in JSON (expected null)", pos_);
        }

        Json parse_bool() {
            if (src_.compare(pos_, 4, "true") == 0) {
                pos_ += 4;
                return Json(true);
            }
            if (src_.compare(pos_, 5, "false") == 0) {
                pos_ += 5;
                return Json(false);
            }
            throw JSONDecodeError("Invalid boolean literal in JSON", pos_);
        }

        static void append_utf8(std::string& out, uint32_t cp) {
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
            }
        }

        uint32_t parse_hex4() {
            if (pos_ + 4 > src_.size()) {
                throw JSONDecodeError("Incomplete unicode escape in JSON", pos_);
            }
            uint32_t val = 0;
            for (int i = 0; i < 4; ++i) {
                char c = src_[pos_++];
                val <<= 4;
                if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
                else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(c - 'A' + 10);
                else throw JSONDecodeError("Invalid hex digit in unicode escape", pos_ - 1);
            }
            return val;
        }

        std::string parse_string() {
            if (next_char() != '"') {
                throw JSONDecodeError("Expected '\"'", pos_ - 1);
            }
            std::string out;
            while (pos_ < src_.size()) {
                char c = src_[pos_++];
                if (c == '"') return out;
                if (static_cast<unsigned char>(c) < 0x20) {
                    throw JSONDecodeError("Unescaped control character in JSON string", pos_ - 1);
                }
                if (c == '\\') {
                    char esc = next_char();
                    switch (esc) {
                        case '"': out.push_back('"'); break;
                        case '\\': out.push_back('\\'); break;
                        case '/': out.push_back('/'); break;
                        case 'b': out.push_back('\b'); break;
                        case 'f': out.push_back('\f'); break;
                        case 'n': out.push_back('\n'); break;
                        case 'r': out.push_back('\r'); break;
                        case 't': out.push_back('\t'); break;
                        case 'u': {
                            uint32_t cp = parse_hex4();
                            if (cp >= 0xD800 && cp <= 0xDBFF) {
                                if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                    pos_ += 2;
                                    uint32_t low = parse_hex4();
                                    if (low >= 0xDC00 && low <= 0xDFFF) {
                                        cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                                    } else {
                                        throw JSONDecodeError("Invalid low surrogate in JSON", pos_);
                                    }
                                }
                            }
                            append_utf8(out, cp);
                            break;
                        }
                        default:
                            throw JSONDecodeError("Invalid escape character in JSON", pos_ - 1);
                    }
                } else {
                    out.push_back(c);
                }
            }
            throw JSONDecodeError("Unterminated string in JSON", pos_);
        }

        Json parse_number() {
            size_t start = pos_;
            if (src_[pos_] == '-') ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                throw JSONDecodeError("Invalid number in JSON", start);
            }
            if (src_[pos_] == '0') {
                ++pos_;
            } else {
                while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
            }

            bool is_float = false;
            if (pos_ < src_.size() && src_[pos_] == '.') {
                is_float = true;
                ++pos_;
                if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                    throw JSONDecodeError("Invalid fraction in JSON number", pos_);
                }
                while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
            }
            if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
                is_float = true;
                ++pos_;
                if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
                if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                    throw JSONDecodeError("Invalid exponent in JSON number", pos_);
                }
                while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
            }

            std::string num_str = src_.substr(start, pos_ - start);
            if (!is_float) {
                char* endptr = nullptr;
                long long iv = std::strtoll(num_str.c_str(), &endptr, 10);
                if (endptr == num_str.c_str() + num_str.size()) {
                    return Json(static_cast<int64_t>(iv));
                }
            }
            char* endptr = nullptr;
            double dv = std::strtod(num_str.c_str(), &endptr);
            if (endptr != num_str.c_str() + num_str.size()) {
                throw JSONDecodeError("Failed to parse number in JSON", start);
            }
            return Json(dv);
        }

        Json parse_array() {
            next_char();  // '['
            ArrayType arr;
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                return Json(std::move(arr));
            }
            while (true) {
                arr.push_back(parse_value());
                skip_ws();
                char c = next_char();
                if (c == ']') break;
                if (c != ',') throw JSONDecodeError("Expected ',' or ']' in JSON array", pos_ - 1);
            }
            return Json(std::move(arr));
        }

        Json parse_object() {
            next_char();  // '{'
            ObjectType obj;
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                return Json(std::move(obj));
            }
            while (true) {
                skip_ws();
                if (pos_ >= src_.size() || src_[pos_] != '"') {
                    throw JSONDecodeError("Expected string key in JSON object", pos_);
                }
                std::string key = parse_string();
                skip_ws();
                if (next_char() != ':') {
                    throw JSONDecodeError("Expected ':' after key in JSON object", pos_ - 1);
                }
                obj[key] = parse_value();
                skip_ws();
                char c = next_char();
                if (c == '}') break;
                if (c != ',') throw JSONDecodeError("Expected ',' or '}' in JSON object", pos_ - 1);
            }
            return Json(std::move(obj));
        }
    };
};

}  // namespace peregrinejet
