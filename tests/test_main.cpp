#include <string>

#include "peregrinejet/peregrinejet.hpp"
#include "test_framework.hpp"

PJ_TEST(VersionMacroAndFunction) {
    PJ_ASSERT_EQ(std::string(peregrinejet::version()), std::string("1.0.0"));
    PJ_ASSERT_EQ(std::string(pj::version()), std::string("1.0.0"));
}

int main() {
    return peregrinejet_test::run_all();
}
