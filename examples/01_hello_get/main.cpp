#include <iostream>
#include "peregrinejet/peregrinejet.hpp"

int main() {
    std::cout << "PeregrineJet v" << pj::version() << "\n";

    try {
        pj::RequestOptions opts;
        opts.params = {{"source", "peregrinejet"}};
        opts.timeout_ms = 5000;

        pj::Response res = pj::get("https://httpbin.org/get", opts);
        res.raise_for_status();

        std::cout << "Status: " << res.status_code << " (" << res.elapsed_ms << " ms)\n";
        std::cout << "Body:\n" << res.text() << "\n";
    } catch (const pj::RequestException& ex) {
        std::cerr << "Request failed: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
