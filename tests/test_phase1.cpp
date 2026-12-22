#include <string>
#include <utility>
#include <vector>

#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

// ----------------------------------------------------------------------------
// Common utilities tests
// ----------------------------------------------------------------------------
PJ_TEST(CommonStringAndEncoding) {
    PJ_ASSERT_EQ(pj::detail::to_lower("Content-Type"), std::string("content-type"));
    PJ_ASSERT_EQ(pj::detail::to_upper("get"), std::string("GET"));
    PJ_ASSERT_EQ(pj::detail::trim("  hello\r\n "), std::string("hello"));

    PJ_ASSERT_EQ(pj::detail::url_encode("hello world!"), std::string("hello%20world%21"));
    PJ_ASSERT_EQ(pj::detail::url_encode("hello world", true), std::string("hello+world"));
    PJ_ASSERT_EQ(pj::detail::url_decode("hello%20world%21"), std::string("hello world!"));
    PJ_ASSERT_EQ(pj::detail::url_decode("hello+world", true), std::string("hello world"));

    PJ_ASSERT_EQ(pj::detail::base64_encode("user:pass"), std::string("dXNlcjpwYXNz"));
    PJ_ASSERT_EQ(pj::detail::base64_encode("a"), std::string("YQ=="));
    PJ_ASSERT_EQ(pj::detail::base64_encode("ab"), std::string("YWI="));

    PJ_ASSERT_TRUE(pj::detail::is_valid_header_name("X-Custom-Header"));
    PJ_ASSERT_TRUE(!pj::detail::is_valid_header_name("Bad:Header"));
    PJ_ASSERT_TRUE(!pj::detail::is_valid_header_name(" Bad"));
    PJ_ASSERT_TRUE(!pj::detail::is_valid_header_name("Bad\r\nHeader"));

    PJ_ASSERT_TRUE(pj::detail::is_valid_header_value("application/json"));
    PJ_ASSERT_TRUE(pj::detail::is_valid_header_value(""));
    PJ_ASSERT_TRUE(!pj::detail::is_valid_header_value(" leading-space"));
    PJ_ASSERT_TRUE(!pj::detail::is_valid_header_value("val\r\nInjected: 1"));
}

// ----------------------------------------------------------------------------
// CaseInsensitiveMap & StatusCodes tests
// ----------------------------------------------------------------------------
PJ_TEST(CaseInsensitiveMapAndStatusCodes) {
    pj::CaseInsensitiveMap headers;
    headers["Content-Type"] = "application/json";
    headers.set("X-Request-Id", "abc-123");

    PJ_ASSERT_TRUE(headers.contains("content-type"));
    PJ_ASSERT_TRUE(headers.contains("CONTENT-TYPE"));
    PJ_ASSERT_EQ(headers.get("x-request-id"), std::string("abc-123"));

    headers["content-type"] = "text/plain";
    PJ_ASSERT_EQ(headers.size(), static_cast<size_t>(2));
    PJ_ASSERT_EQ(headers.get("Content-Type"), std::string("text/plain"));
    PJ_ASSERT_EQ(headers.begin()->first, std::string("content-type"));

    PJ_ASSERT_TRUE(headers.erase("X-REQUEST-ID"));
    PJ_ASSERT_EQ(headers.size(), static_cast<size_t>(1));

    PJ_ASSERT_EQ(static_cast<int>(pj::codes::ok), 200);
    PJ_ASSERT_EQ(static_cast<int>(pj::codes::not_found), 404);
    PJ_ASSERT_TRUE(pj::codes::is_redirect_status(pj::codes::moved_permanently));
    PJ_ASSERT_TRUE(pj::codes::is_redirect_status(pj::codes::temporary_redirect));
    PJ_ASSERT_TRUE(!pj::codes::is_redirect_status(pj::codes::ok));
    PJ_ASSERT_EQ(std::string(pj::codes::reason_phrase(200)), std::string("OK"));
}

// ----------------------------------------------------------------------------
// Exceptions tests
// ----------------------------------------------------------------------------
PJ_TEST(ExceptionsHierarchy) {
    bool caught_base = false;
    try {
        throw pj::ConnectTimeout("timed out", 0, "https://example.com");
    } catch (const pj::Timeout& ex) {
        caught_base = (ex.url() == "https://example.com");
    }
    PJ_ASSERT_TRUE(caught_base);

    bool caught_http = false;
    try {
        throw pj::HTTPError("404 Not Found", 404, "https://example.com/missing");
    } catch (const pj::RequestException& ex) {
        caught_http = (ex.status_code() == 404);
    }
    PJ_ASSERT_TRUE(caught_http);
}

// ----------------------------------------------------------------------------
// Json AST tests
// ----------------------------------------------------------------------------
PJ_TEST(JsonParseAndDump) {
    pj::Json obj = pj::Json::object();
    obj["name"] = "PeregrineJet";
    obj["version"] = 1;
    obj["active"] = true;
    obj["tags"] = pj::Json::array();
    obj["tags"].push_back("http");
    obj["tags"].push_back("cpp11");

    std::string raw = obj.dump();
    pj::Json parsed = pj::Json::parse(raw);
    PJ_ASSERT_TRUE(parsed.is_object());
    PJ_ASSERT_EQ(parsed["name"].as_string(), std::string("PeregrineJet"));
    PJ_ASSERT_EQ(parsed["version"].as_int(), 1);
    PJ_ASSERT_TRUE(parsed["active"].as_bool());
    PJ_ASSERT_EQ(parsed["tags"].size(), static_cast<size_t>(2));
    PJ_ASSERT_EQ(parsed["tags"][1].as_string(), std::string("cpp11"));

    // Unicode \u0041 -> 'A'
    pj::Json u = pj::Json::parse("{\"ch\":\"\\u0041\"}");
    PJ_ASSERT_EQ(u["ch"].as_string(), std::string("A"));

    bool threw_json = false;
    try {
        pj::Json::parse("{bad json");
    } catch (const pj::JSONDecodeError&) {
        threw_json = true;
    }
    PJ_ASSERT_TRUE(threw_json);
}

// ----------------------------------------------------------------------------
// Url parser tests
// ----------------------------------------------------------------------------
PJ_TEST(UrlParseAndResolve) {
    pj::Url u = pj::Url::parse("HTTPS://alice:s3cr3t@Example.COM:8443/api/v1/items?page=2#top");
    PJ_ASSERT_EQ(u.scheme, std::string("https"));
    PJ_ASSERT_EQ(u.username, std::string("alice"));
    PJ_ASSERT_EQ(u.password, std::string("s3cr3t"));
    PJ_ASSERT_EQ(u.host, std::string("example.com"));
    PJ_ASSERT_EQ(u.port, 8443);
    PJ_ASSERT_EQ(u.effective_port(), 8443);
    PJ_ASSERT_EQ(u.path, std::string("/api/v1/items"));
    PJ_ASSERT_EQ(u.query, std::string("page=2"));
    PJ_ASSERT_EQ(u.fragment, std::string("top"));
    PJ_ASSERT_EQ(u.path_url(), std::string("/api/v1/items?page=2"));
    PJ_ASSERT_EQ(u.defrag_auth(), std::string("https://example.com:8443/api/v1/items?page=2"));

    // IPv6 host
    pj::Url v6 = pj::Url::parse("http://[::1]:8080/health");
    PJ_ASSERT_EQ(v6.host, std::string("::1"));
    PJ_ASSERT_EQ(v6.port, 8080);
    PJ_ASSERT_EQ(v6.host_port(), std::string("[::1]:8080"));

    // Relative & protocol-relative resolution
    pj::Url r1 = u.resolve_relative("../users?active=1");
    PJ_ASSERT_EQ(r1.to_string(), std::string("https://alice:s3cr3t@example.com:8443/api/users?active=1#top"));

    pj::Url r2 = u.resolve_relative("//cdn.example.org/app.js");
    PJ_ASSERT_EQ(r2.scheme, std::string("https"));
    PJ_ASSERT_EQ(r2.host, std::string("cdn.example.org"));
    PJ_ASSERT_EQ(r2.path, std::string("/app.js"));

    // MissingSchema
    bool threw_schema = false;
    try {
        pj::Url::parse("example.com/test");
    } catch (const pj::MissingSchema&) {
        threw_schema = true;
    }
    PJ_ASSERT_TRUE(threw_schema);

    // Query param appending
    pj::Url q = pj::Url::parse("https://api.example.com/search?q=cpp");
    q.append_query_params({{"page", "2"}, {"sort", "asc"}});
    PJ_ASSERT_EQ(q.query, std::string("q=cpp&page=2&sort=asc"));
}
