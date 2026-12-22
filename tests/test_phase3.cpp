#include <string>
#include <vector>

#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

// ----------------------------------------------------------------------------
// CookieJar tests
// ----------------------------------------------------------------------------
PJ_TEST(CookieJarExtractAndMatch) {
    pj::CookieJar jar;
    pj::Url req_url = pj::Url::parse("https://api.example.com/v1/login");

    jar.extract_from_response(req_url, {
        "session_id=xyz123; Domain=.example.com; Path=/; HttpOnly; Secure",
        "v1_only=abc; Path=/v1"
    });

    PJ_ASSERT_EQ(jar.size(), static_cast<size_t>(2));
    PJ_ASSERT_EQ(jar.get("session_id"), std::string("xyz123"));

    // Subdomain gets Domain=.example.com cookie, but NOT host-only v1_only cookie
    std::string sub_hdr = jar.cookie_header_for(pj::Url::parse("https://sub.example.com/v1/profile"));
    PJ_ASSERT_EQ(sub_hdr, std::string("session_id=xyz123"));

    // Origin host + /v1/profile gets both, longest path first
    std::string hdr = jar.cookie_header_for(pj::Url::parse("https://api.example.com/v1/profile"));
    PJ_ASSERT_EQ(hdr, std::string("v1_only=abc; session_id=xyz123"));

    // Plain HTTP should NOT send Secure cookie
    std::string http_hdr = jar.cookie_header_for(pj::Url::parse("http://api.example.com/v1/profile"));
    PJ_ASSERT_TRUE(http_hdr.find("session_id") == std::string::npos);

    // Max-Age=0 deletes cookie
    jar.extract_from_response(req_url, {"session_id=; Domain=example.com; Path=/; Max-Age=0"});
    PJ_ASSERT_TRUE(!jar.contains("session_id"));
}

// ----------------------------------------------------------------------------
// HookRegistry tests
// ----------------------------------------------------------------------------
PJ_TEST(HookRegistryMergeAndDispatch) {
    pj::HookRegistry session_hooks;
    pj::HookRegistry req_hooks;

    std::vector<std::string> log;
    session_hooks.on_response([&](pj::Response& r) {
        log.push_back("session:" + std::to_string(r.status_code));
    });
    req_hooks.on_response([&](pj::Response& r) {
        log.push_back("req:" + r.url);
    });

    pj::HookRegistry merged = pj::HookRegistry::merge(session_hooks, req_hooks);
    pj::Response res;
    res.status_code = 200;
    res.url = "https://example.com";
    merged.dispatch_response(res);

    PJ_ASSERT_EQ(log.size(), static_cast<size_t>(2));
    PJ_ASSERT_EQ(log[0], std::string("session:200"));
    PJ_ASSERT_EQ(log[1], std::string("req:https://example.com"));
}

// ----------------------------------------------------------------------------
// Auth tests (Basic, Bearer, Digest)
// ----------------------------------------------------------------------------
PJ_TEST(AuthBasicBearerAndDigest) {
    pj::PreparedRequest prep;
    prep.prepare("GET", "https://example.com/private");

    pj::HTTPBasicAuth basic("alice", "wonderland");
    basic.apply(prep);
    PJ_ASSERT_EQ(prep.headers.get("Authorization"), std::string("Basic YWxpY2U6d29uZGVybGFuZA=="));

    pj::BearerAuth bearer("tok_123");
    bearer.apply(prep);
    PJ_ASSERT_EQ(prep.headers.get("Authorization"), std::string("Bearer tok_123"));

    // Digest 401 challenge-response flow
    pj::HTTPDigestAuth digest("Mufasa", "Circle Of Life");
    pj::Response r401;
    r401.status_code = pj::codes::unauthorized;
    r401.request = prep;
    r401.headers.set("WWW-Authenticate",
        "Digest realm=\"testrealm@host.com\", qop=\"auth\", "
        "nonce=\"dcd98b7102dd2f0e8b11d0f600bfb0c093\", "
        "opaque=\"5ccc069c403ebaf9f0171e9517f40e41\"");

    bool retried = digest.on_response(r401, [&](pj::PreparedRequest& retry_req) -> pj::Response {
        std::string auth = retry_req.headers.get("Authorization");
        PJ_ASSERT_TRUE(auth.find("Digest username=\"Mufasa\"") == 0);
        PJ_ASSERT_TRUE(auth.find("realm=\"testrealm@host.com\"") != std::string::npos);
        PJ_ASSERT_TRUE(auth.find("qop=\"auth\"") != std::string::npos);
        PJ_ASSERT_TRUE(auth.find("response=\"") != std::string::npos);

        pj::Response ok;
        ok.status_code = 200;
        ok.body = "authenticated";
        ok.request = retry_req;
        return ok;
    });

    PJ_ASSERT_TRUE(retried);
    PJ_ASSERT_EQ(r401.status_code, 200);
    PJ_ASSERT_EQ(r401.history.size(), static_cast<size_t>(1));
    PJ_ASSERT_EQ(r401.history[0].status_code, 401);
}
