#pragma once

#include <chrono>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace peregrinejet_test {

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

struct Registrar {
    Registrar(const std::string& name, std::function<void()> fn) {
        registry().push_back(TestCase{name, std::move(fn)});
    }
};

inline int run_all() {
    int passed = 0;
    int failed = 0;
    auto start_all = std::chrono::steady_clock::now();

    for (const auto& tc : registry()) {
        try {
            tc.fn();
            std::cout << "[  PASSED  ] " << tc.name << "\n";
            ++passed;
        } catch (const std::exception& ex) {
            std::cerr << "[  FAILED  ] " << tc.name << " : " << ex.what() << "\n";
            ++failed;
        } catch (...) {
            std::cerr << "[  FAILED  ] " << tc.name << " : unknown exception\n";
            ++failed;
        }
    }

    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start_all).count();

    std::cout << "[==========] Total tests executed: " << (passed + failed)
              << " across " << elapsed_ms << " ms.\n";
    std::cout << "[  PASSED  ] " << passed << " tests passed.\n";
    if (failed > 0) {
        std::cerr << "[  FAILED  ] " << failed << " tests failed.\n";
        return 1;
    }
    std::cout << "[  ALL TESTS PASSED!  ]\n";
    return 0;
}

}  // namespace peregrinejet_test

#define PJ_TEST(name) \
    static void pj_test_##name(); \
    static peregrinejet_test::Registrar pj_reg_##name(#name, pj_test_##name); \
    static void pj_test_##name()

#define PJ_ASSERT_TRUE(cond) \
    do { \
        if (!(cond)) { \
            std::ostringstream oss; \
            oss << "Assertion failed: " #cond " (" << __FILE__ << ":" << __LINE__ << ")"; \
            throw std::runtime_error(oss.str()); \
        } \
    } while (0)

#define PJ_ASSERT_EQ(a, b) \
    do { \
        if (!((a) == (b))) { \
            std::ostringstream oss; \
            oss << "Assertion failed: " #a " == " #b " (" << __FILE__ << ":" << __LINE__ << ")"; \
            throw std::runtime_error(oss.str()); \
        } \
    } while (0)
