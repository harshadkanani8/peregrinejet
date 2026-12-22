#include <memory>
#include <string>
#include <vector>

#include "mock_adapter.hpp"
#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

// ============================================================================
// HTTP Behavioral Test Suite
// ============================================================================

// Invalid URL, whitespace trimming, and mixed-case scheme normalization
PJ_TEST(HttpBehaviorUrlValidationAndNormalization) {
    // MissingSchema
    bool threw_missing = false;
    try { pj::Url::parse("example.com/get"); } catch (const pj::MissingSchema&) { threw_missing = true; }
    PJ_ASSERT_TRUE(threw_missing);

    // Empty URL & invalid labels -> InvalidURL
    for (const std::string& bad : std::vector<std::string>{"", "http://", "https://.example.com", "https://*example.com", "https://example.com:99999"}) {
        bool threw = false;
        try { pj::Url::parse(bad); } catch (const pj::InvalidURL&) { threw = true; }
        PJ_ASSERT_TRUE(threw);
    }

    // Leading whitespace trimmed & mixed-case scheme lowercased
    pj::Url u = pj::Url::parse("   HtTpS://Example.COM/Path");
    PJ_ASSERT_EQ(u.scheme, std::string("https"));
    PJ_ASSERT_EQ(u.host, std::string("example.com"));
    PJ_ASSERT_EQ(u.path, std::string("/Path"));
}

// Content-Length rules for bodiless and empty-body requests
PJ_TEST(HttpBehaviorContentLengthRules) {
    for (const std::string& m : std::vector<std::string>{"GET", "HEAD"}) {
        pj::Request req;
        req.method = m;
        req.url = "https://example.com/test";
        pj::PreparedRequest prep = req.prepare();
        PJ_ASSERT_TRUE(!prep.headers.contains("Content-Length"));
    }

    for (const std::string& m : std::vector<std::string>{"POST", "PUT", "PATCH", "DELETE"}) {
        pj::Request req;
        req.method = m;
        req.url = "https://example.com/test";
        pj::PreparedRequest prep = req.prepare();
        PJ_ASSERT_EQ(prep.headers.get("Content-Length"), std::string("0"));
    }
}

// Avoid double-encoding path segments and insert query params before fragment
PJ_TEST(HttpBehaviorPathNotDoubleEncodedAndParamsBeforeFragment) {
    pj::Request req;
    req.method = "GET";
    req.url = "https://example.com/foo%20bar#frag";
    req.params = {{"a", "1"}, {"b", "two words"}};
    pj::PreparedRequest prep = req.prepare();

    PJ_ASSERT_EQ(prep.url, std::string("https://example.com/foo%20bar?a=1&b=two+words#frag"));
    PJ_ASSERT_EQ(prep.path_url(), std::string("/foo%20bar?a=1&b=two+words"));
}

// Redirect method/body rewriting (301/302/303 vs 307/308), header cleanup,
// and fragment preservation across redirects
PJ_TEST(HttpBehaviorRedirectMethodBodyAndFragmentMatrix) {
    auto make_session = [](int status_code, const std::string& loc, std::string& seen_method, std::string& seen_body, bool& had_ct) {
        auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
            [status_code, loc, &seen_method, &seen_body, &had_ct](const pj::PreparedRequest& req, const pj::RequestOptions&) -> pj::Response {
                pj::Response r;
                r.content_consumed = true;
                if (req.parsed_url.path == "/start") {
                    r.status_code = status_code;
                    r.headers.set("Location", loc);
                    return r;
                }
                seen_method = req.method;
                seen_body = req.body;
                had_ct = req.headers.contains("Content-Type");
                r.status_code = 200;
                return r;
            });
        auto s = std::make_shared<pj::Session>();
        s->mount("https://", mock);
        return s;
    };

    // 301, 302, 303: POST -> GET and body/Content-Type purged
    for (int code : std::vector<int>{301, 302, 303}) {
        std::string method, body;
        bool had_ct = true;
        auto s = make_session(code, "/target", method, body, had_ct);
        pj::RequestOptions opts;
        opts.data = "payload=1";
        opts.headers.set("Content-Type", "text/plain");
        pj::Response r = s->post("https://example.com/start#sec1", opts);
        PJ_ASSERT_EQ(r.status_code, 200);
        PJ_ASSERT_EQ(method, std::string("GET"));
        PJ_ASSERT_EQ(body, std::string(""));
        PJ_ASSERT_TRUE(!had_ct);
        // Fragment maintained across redirect
        PJ_ASSERT_EQ(r.url, std::string("https://example.com/target#sec1"));
    }

    // 301, 302, 303: HEAD stays HEAD (even when allow_redirects=true)
    for (int code : std::vector<int>{301, 302, 303}) {
        std::string method, body;
        bool had_ct = false;
        auto s = make_session(code, "/target", method, body, had_ct);
        pj::RequestOptions opts;
        opts.allow_redirects = true;
        pj::Response r = s->request("HEAD", "https://example.com/start", opts);
        PJ_ASSERT_EQ(r.status_code, 200);
        PJ_ASSERT_EQ(method, std::string("HEAD"));
    }

    // 307, 308: POST stays POST and preserves body + Content-Type
    for (int code : std::vector<int>{307, 308}) {
        std::string method, body;
        bool had_ct = false;
        auto s = make_session(code, "/target", method, body, had_ct);
        pj::RequestOptions opts;
        opts.data = "keep_me";
        opts.headers.set("Content-Type", "text/plain");
        pj::Response r = s->post("https://example.com/start", opts);
        PJ_ASSERT_EQ(r.status_code, 200);
        PJ_ASSERT_EQ(method, std::string("POST"));
        PJ_ASSERT_EQ(body, std::string("keep_me"));
        PJ_ASSERT_TRUE(had_ct);
    }
}

// Set-Cookie extraction on redirects, per-request cookie override, and non-persistence
PJ_TEST(HttpBehaviorCookiesOnRedirectAndOverride) {
    auto mock = std::make_shared<peregrinejet_test::MockAdapter>(
        [](const pj::PreparedRequest& req, const pj::RequestOptions&) -> pj::Response {
            pj::Response r;
            r.content_consumed = true;
            if (req.parsed_url.path == "/redir") {
                r.status_code = 301;
                r.headers.set("Location", "/dest");
                r.raw_set_cookies.push_back("from_301=yes; Path=/");
                return r;
            }
            r.status_code = 200;
            r.body = req.headers.get("Cookie");
            return r;
        });

    pj::Session s;
    s.mount("https://", mock);
    pj::Response r1 = s.get("https://example.com/redir");
    PJ_ASSERT_TRUE(r1.text().find("from_301=yes") != std::string::npos);

    // Per-request cookie overrides session cookie, but is NOT persisted to session
    s.cookies.set("k", "session_val", "example.com", "/");
    pj::RequestOptions opts;
    opts.cookies["k"] = "req_val";
    pj::Response r2 = s.get("https://example.com/dest", opts);
    PJ_ASSERT_TRUE(r2.text().find("k=req_val") != std::string::npos);
    PJ_ASSERT_EQ(s.cookies.get("k"), std::string("session_val"));
}

// Authorization stripping (http:80 -> https:443 keeps auth, https -> http strips, cross-host strips)
PJ_TEST(HttpBehaviorAuthStrippingRules) {
    PJ_ASSERT_TRUE(!pj::Session::should_strip_auth(
        pj::Url::parse("http://example.com/a"),
        pj::Url::parse("https://example.com/b")));
    PJ_ASSERT_TRUE(pj::Session::should_strip_auth(
        pj::Url::parse("https://example.com/a"),
        pj::Url::parse("http://example.com/b")));
    PJ_ASSERT_TRUE(pj::Session::should_strip_auth(
        pj::Url::parse("https://a.example.com/a"),
        pj::Url::parse("https://b.example.com/b")));
}

// Header CRLF injection validation & longest-prefix adapter mounting
PJ_TEST(HttpBehaviorHeaderValidationAndAdapterMountOrder) {
    pj::Request bad;
    bad.method = "GET";
    bad.url = "https://example.com/";
    bad.headers.set("X-Bad", "val\r\nEvil: 1");
    bool threw_hdr = false;
    try { bad.prepare(); } catch (const pj::InvalidHeader&) { threw_hdr = true; }
    PJ_ASSERT_TRUE(threw_hdr);

    auto general = std::make_shared<peregrinejet_test::MockAdapter>(
        [](const pj::PreparedRequest&, const pj::RequestOptions&) {
            pj::Response r; r.status_code = 200; r.body = "general"; r.content_consumed = true; return r;
        });
    auto specific = std::make_shared<peregrinejet_test::MockAdapter>(
        [](const pj::PreparedRequest&, const pj::RequestOptions&) {
            pj::Response r; r.status_code = 200; r.body = "specific"; r.content_consumed = true; return r;
        });

    pj::Session s;
    s.mount("https://api.example.com", specific);
    s.mount("https://", general);  // Mounted AFTER longer prefix; longest must still win

    PJ_ASSERT_EQ(s.get("https://api.example.com/v1").text(), std::string("specific"));
    PJ_ASSERT_EQ(s.get("https://other.example.com/v1").text(), std::string("general"));
}
