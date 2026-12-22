cmake_minimum_required(VERSION 3.14)
project(PeregrineJet VERSION 1.0.0 LANGUAGES CXX)

# =============================================================================
# C++ Standard Configuration
# =============================================================================
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler warnings
if(MSVC)
    add_compile_options(/W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -O2)
endif()

# =============================================================================
# Dependencies
# =============================================================================
find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(ZLIB QUIET)

# =============================================================================
# PeregrineJet Library Target (Header-Only Library)
# =============================================================================
add_library(peregrinejet INTERFACE)
add_library(peregrinejet::peregrinejet ALIAS peregrinejet)
add_library(peregrine::jet ALIAS peregrinejet)

target_include_directories(peregrinejet INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(peregrinejet INTERFACE
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
)

if(ZLIB_FOUND)
    target_compile_definitions(peregrinejet INTERFACE PEREGRINEJET_HAS_ZLIB=1)
    target_link_libraries(peregrinejet INTERFACE ZLIB::ZLIB)
endif()

if(WIN32)
    target_link_libraries(peregrinejet INTERFACE ws2_32)
endif()

# =============================================================================
# Testing
# =============================================================================
option(PEREGRINEJET_BUILD_TESTS "Build PeregrineJet unit tests" ON)
if(PEREGRINEJET_BUILD_TESTS)
    enable_testing()
    add_executable(peregrinejet_tests
        tests/test_main.cpp
        tests/test_phase1.cpp
        tests/test_phase2.cpp
        tests/test_phase3.cpp
        tests/test_phase4.cpp
        tests/test_phase5.cpp
        tests/test_phase6.cpp
        tests/test_phase7.cpp
        tests/test_phase8.cpp
        tests/test_http_behavior.cpp
    )
    target_include_directories(peregrinejet_tests PRIVATE tests include)
    target_link_libraries(peregrinejet_tests PRIVATE peregrinejet)
    add_test(NAME PeregrineJetUnitTests COMMAND peregrinejet_tests)
endif()

# =============================================================================
# Installation Rules (Exporting to other CMake projects)
# =============================================================================
include(GNUInstallDirs)

install(TARGETS peregrinejet
    EXPORT PeregrineJetTargets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(DIRECTORY include/peregrinejet
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(FILES LICENSE NOTICE THIRD_PARTY_LICENSES.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)
