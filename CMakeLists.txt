cmake_minimum_required(VERSION 3.16)
project(epoll_tcp_proxy LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "This project requires Linux. Build in WSL or a Linux environment.")
endif()

option(CMAKE_EXPORT_COMPILE_COMMANDS "Export compile commands for editor tooling" ON)

add_executable(epoll_tcp_proxy
    src/main.cpp
    src/proxy_server.cpp
    src/session.cpp
    src/buffer.cpp
)

target_compile_features(epoll_tcp_proxy PRIVATE cxx_std_17)
set_target_properties(epoll_tcp_proxy PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(epoll_tcp_proxy PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(epoll_tcp_proxy PRIVATE _GNU_SOURCE)

include(CTest)
if(BUILD_TESTING)
    add_executable(buffer_test
        tests/buffer_test.cpp
        src/buffer.cpp
        src/session.cpp
    )
    target_include_directories(buffer_test PRIVATE src)
    target_compile_features(buffer_test PRIVATE cxx_std_17)
    set_target_properties(buffer_test PROPERTIES CXX_EXTENSIONS OFF)
    target_compile_options(buffer_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME buffer COMMAND buffer_test)
endif()
