cmake_minimum_required(VERSION 3.14)
project(LoggerLite CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Build type defaults to Release for performance.
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_FLAGS_DEBUG   "-g -O0 -Wall -Wextra -pthread")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG -pthread")

find_package(Threads REQUIRED)

include_directories(include)

set(COMMON_SRCS
    src/log_message.cpp
    src/log_queue.cpp
    src/disk_buffer.cpp
)

# ── log_server ──────────────────────────────────────────────────────────────
add_executable(log_server
    server_main.cpp
    src/log_server.cpp
    ${COMMON_SRCS}
)
target_link_libraries(log_server Threads::Threads)

# ── log_client ──────────────────────────────────────────────────────────────
add_executable(log_client
    client_main.cpp
    src/log_client.cpp
    ${COMMON_SRCS}
)
target_link_libraries(log_client Threads::Threads)
