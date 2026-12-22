#include <string>
#include <vector>

#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

// ----------------------------------------------------------------------------
// MultipartEncoder tests
// ----------------------------------------------------------------------------
PJ_TEST(MultipartEncoding) {
    pj::FormFields fields = {{"title", "test upload"}};
    std::vector<pj::FormFile> files = {
        pj::FormFile::from_bytes("file", "hello.txt", "hello world", "text/plain")
    };

    auto encoded = pj::MultipartEncoder::encode(fields, files, "TESTBOUNDARY");
    PJ_ASSERT_EQ(encoded.second, std::string("multipart/form-data; boundary=TESTBOUNDARY"));
    PJ_ASSERT_TRUE(encoded.first.find("--TESTBOUNDARY\r\n") != std::string::npos);
    PJ_ASSERT_TRUE(encoded.first.find("name=\"title\"\r\n\r\ntest upload\r\n") != std::string::npos);
    PJ_ASSERT_TRUE(encoded.first.find("filename=\"hello.txt\"") != std::string::npos);
    PJ_ASSERT_TRUE(encoded.first.find("Content-Type: text/plain\r\n\r\nhello world\r\n") != std::string::npos);
    PJ_ASSERT_TRUE(encoded.first.find("--TESTBOUNDARY--\r\n") != std::string::npos);
}

// ----------------------------------------------------------------------------
// PreparedRequest tests
// ----------------------------------------------------------------------------
PJ_TEST(PreparedRequestJsonAndBasicAuth) {
    pj::Request req;
    req.method = "post";
    req.url = "https://api.example.com/v1/users";
    req.params = {{"active", "true"}};
    req.json = pj::Json::object();
    req.json["name"] = "Harshad";
    req.has_json = true;
    req.auth_user = "admin";
    req.auth_pass = "secret";
    req.has_basic_auth = true;

    pj::PreparedRequest prep = req.prepare();
    PJ_ASSERT_EQ(prep.method, std::string("POST"));
    PJ_ASSERT_EQ(prep.url, std::string("https://api.example.com/v1/users?active=true"));
    PJ_ASSERT_EQ(prep.headers.get("Content-Type"), std::string("application/json"));
    PJ_ASSERT_EQ(prep.headers.get("Authorization"), std::string("Basic YWRtaW46c2VjcmV0"));
    PJ_ASSERT_EQ(prep.body, std::string("{\"name\":\"Harshad\"}"));
    PJ_ASSERT_EQ(prep.headers.get("Content-Length"), std::string("18"));
}

PJ_TEST(PreparedRequestEmptyPostSetsContentLengthZero) {
    pj::Request req;
    req.method = "POST";
    req.url = "https://api.example.com/ping";
    pj::PreparedRequest prep = req.prepare();
    PJ_ASSERT_EQ(prep.headers.get("Content-Length"), std::string("0"));
}

// ----------------------------------------------------------------------------
// Wire Serializer & Incremental Response Parser tests
// ----------------------------------------------------------------------------
PJ_TEST(WireSerializeAndFixedResponseParse) {
    pj::Request req;
    req.method = "GET";
    req.url = "http://example.com/hello?a=1";
    req.headers.set("User-Agent", "PeregrineJet/1.0");
    pj::PreparedRequest prep = req.prepare();

    std::string raw_req = pj::wire::serialize_request(prep);
    PJ_ASSERT_TRUE(raw_req.find("GET /hello?a=1 HTTP/1.1\r\n") == 0);
    PJ_ASSERT_TRUE(raw_req.find("Host: example.com\r\n") != std::string::npos);
    PJ_ASSERT_TRUE(raw_req.find("User-Agent: PeregrineJet/1.0\r\n") != std::string::npos);

    std::string raw_resp =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Set-Cookie: sid=abc; HttpOnly\r\n"
        "Set-Cookie: theme=dark; Path=/\r\n"
        "Content-Length: 11\r\n"
        "\r\n"
        "{\"ok\":true}";

    pj::wire::HttpResponseParser parser("GET");
    // Feed in small 7-byte slices to test incremental buffering
    for (size_t i = 0; i < raw_resp.size(); i += 7) {
        size_t n = (i + 7 <= raw_resp.size()) ? 7 : (raw_resp.size() - i);
        parser.feed(raw_resp.data() + i, n);
    }

    PJ_ASSERT_TRUE(parser.is_done());
    pj::Response res = parser.build_response(prep);
    PJ_ASSERT_EQ(res.status_code, 200);
    PJ_ASSERT_TRUE(res.ok());
    PJ_ASSERT_EQ(res.raw_set_cookies.size(), static_cast<size_t>(2));
    PJ_ASSERT_EQ(res.text(), std::string("{\"ok\":true}"));
    PJ_ASSERT_TRUE(res.json()["ok"].as_bool());
}

PJ_TEST(WireChunkedResponseParseAndLines) {
    pj::Request req;
    req.method = "GET";
    req.url = "http://example.com/stream";
    pj::PreparedRequest prep = req.prepare();

    std::string raw_resp =
        "HTTP/1.1 200 OK\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "6;ext=1\r\n"
        "line1\n\r\n"
        "6\r\n"
        "line2\n\r\n"
        "0\r\n"
        "\r\n";

    pj::wire::HttpResponseParser parser("GET");
    // Feed 3 bytes at a time to stress-test chunk state machine
    for (size_t i = 0; i < raw_resp.size(); i += 3) {
        size_t n = (i + 3 <= raw_resp.size()) ? 3 : (raw_resp.size() - i);
        parser.feed(raw_resp.data() + i, n);
    }

    PJ_ASSERT_TRUE(parser.is_done());
    pj::Response res = parser.build_response(prep);
    PJ_ASSERT_EQ(res.text(), std::string("line1\nline2\n"));

    std::vector<std::string> lines;
    res.iter_lines([&](const std::string& line) -> bool {
        lines.push_back(line);
        return true;
    }, 4);
    PJ_ASSERT_EQ(lines.size(), static_cast<size_t>(2));
    PJ_ASSERT_EQ(lines[0], std::string("line1"));
    PJ_ASSERT_EQ(lines[1], std::string("line2"));
}

PJ_TEST(WireHeadResponseIgnoresContentLengthBody) {
    pj::Request req;
    req.method = "HEAD";
    req.url = "http://example.com/bigfile";
    pj::PreparedRequest prep = req.prepare();

    std::string raw_resp =
        "HTTP/1.1 200 OK\r\n"
        "Content-Length: 1048576\r\n"
        "\r\n";

    pj::wire::HttpResponseParser parser("HEAD");
    parser.feed(raw_resp);
    PJ_ASSERT_TRUE(parser.is_done());
    PJ_ASSERT_EQ(parser.body(), std::string(""));
}
