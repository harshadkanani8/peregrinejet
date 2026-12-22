#include <iostream>
#include "peregrinejet/peregrinejet.hpp"

int main() {
    pj::Session session;
    session.headers.set("X-Client-App", "PeregrineJet-Demo");

    try {
        // 1. Set a cookie via server response (follows redirect automatically)
        pj::Response r1 = session.get("https://httpbin.org/cookies/set/session_token/abc123");
        r1.raise_for_status();

        // 2. Cookie persists on subsequent requests in the same Session
        pj::Response r2 = session.get("https://httpbin.org/cookies");
        r2.raise_for_status();

        std::cout << "Session cookies: " << r2.json()["cookies"].dump(2) << "\n";
    } catch (const pj::RequestException& ex) {
        std::cerr << "Session error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
