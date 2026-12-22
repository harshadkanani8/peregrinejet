#include <iostream>
#include "peregrinejet/peregrinejet.hpp"

int main() {
    pj::Session session;

    try {
        // 1. Streaming line-by-line
        pj::RequestOptions stream_opts;
        stream_opts.stream = true;
        pj::Response stream_res = session.get("https://httpbin.org/stream/5", stream_opts);
        stream_res.raise_for_status();

        int count = 0;
        stream_res.iter_lines([&](const std::string& line) -> bool {
            if (!line.empty()) {
                std::cout << "[Line " << ++count << "] " << line << "\n";
            }
            return true;
        });

        // 2. Multipart file upload
        pj::RequestOptions upload_opts;
        upload_opts.form = {{"description", "PeregrineJet upload test"}};
        upload_opts.files.push_back(
            pj::FormFile::from_bytes("attachment", "note.txt", "Hello from PeregrineJet!", "text/plain"));

        pj::Response up_res = session.post("https://httpbin.org/post", upload_opts);
        up_res.raise_for_status();
        std::cout << "Uploaded file echoed: " << up_res.json()["files"].dump(2) << "\n";
    } catch (const pj::RequestException& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
