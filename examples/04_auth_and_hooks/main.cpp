#include <iostream>
#include <memory>
#include "peregrinejet/peregrinejet.hpp"

int main() {
    pj::Session session;
    session.auth = std::make_shared<pj::BearerAuth>("demo-jwt-token");

    session.hooks.on_response([](pj::Response& r) {
        std::cout << "[Hook] " << r.request.method << " " << r.url
                  << " -> " << r.status_code << " (" << r.elapsed_ms << " ms)\n";
    });

    try {
        pj::Response res = session.get("https://httpbin.org/bearer");
        res.raise_for_status();
        std::cout << "Authenticated: " << res.json()["authenticated"].as_bool() << "\n";
    } catch (const pj::RequestException& ex) {
        std::cerr << "Auth error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
