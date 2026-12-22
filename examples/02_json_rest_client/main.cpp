#include <iostream>
#include "peregrinejet/peregrinejet.hpp"

int main() {
    try {
        pj::Json payload = pj::Json::object();
        payload["project"] = "PeregrineJet";
        payload["language"] = "C++11";
        payload["features"] = pj::Json::array();
        payload["features"].push_back("Header-Only");
        payload["features"].push_back("Connection-Pooling");

        pj::RequestOptions opts;
        opts.timeout_ms = 5000;

        pj::Response res = pj::post("https://httpbin.org/post", payload, opts);
        res.raise_for_status();

        pj::Json body = res.json();
        std::cout << "Echoed JSON:\n" << body["json"].dump(2) << "\n";
    } catch (const pj::RequestException& ex) {
        std::cerr << "REST error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
