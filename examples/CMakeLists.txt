cmake_minimum_required(VERSION 3.14)
project(PeregrineJetExamples LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(ZLIB QUIET)

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../include)

set(PJ_EXAMPLES
    01_hello_get
    02_json_rest_client
    03_sessions_and_cookies
    04_auth_and_hooks
    05_streaming_and_uploads
)

foreach(ex ${PJ_EXAMPLES})
    add_executable(${ex} ${ex}/main.cpp)
    target_link_libraries(${ex} PRIVATE OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
    if(ZLIB_FOUND)
        target_compile_definitions(${ex} PRIVATE PEREGRINEJET_HAS_ZLIB=1)
        target_link_libraries(${ex} PRIVATE ZLIB::ZLIB)
    endif()
    if(WIN32)
        target_link_libraries(${ex} PRIVATE ws2_32)
    endif()
endforeach()
