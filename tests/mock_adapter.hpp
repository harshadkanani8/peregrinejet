#pragma once

#include <functional>
#include <vector>

#include "peregrinejet/peregrinejet.hpp"

namespace peregrinejet_test {

// In-memory BaseAdapter (mirrors Peregrine++ TestClient's socket-free testing)
class MockAdapter : public pj::BaseAdapter {
public:
    using Handler = std::function<pj::Response(const pj::PreparedRequest&, const pj::RequestOptions&)>;

    explicit MockAdapter(Handler handler) : handler_(std::move(handler)) {}

    pj::Response send(const pj::PreparedRequest& req, const pj::RequestOptions& opts) override {
        sent_requests.push_back(req);
        pj::Response res = handler_(req, opts);
        res.request = req;
        if (res.url.empty()) res.url = req.url;
        return res;
    }

    void close() override {
        closed = true;
    }

    std::vector<pj::PreparedRequest> sent_requests;
    bool closed = false;

private:
    Handler handler_;
};

}  // namespace peregrinejet_test
