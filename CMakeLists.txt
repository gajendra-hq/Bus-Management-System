cmake_minimum_required(VERSION 3.16)
project(RaajDootServer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compile SQLite3 amalgamation as C
add_library(sqlite3 STATIC third_party/sqlite3.c)
target_include_directories(sqlite3 PUBLIC third_party)

# Main RAAJ DOOT C++ Server
add_executable(raajdoot_server server.cpp)
target_include_directories(raajdoot_server PRIVATE third_party)
target_compile_definitions(raajdoot_server PRIVATE ASIO_STANDALONE CROW_MAIN)

target_link_libraries(raajdoot_server PRIVATE sqlite3)

if(WIN32)
    target_link_libraries(raajdoot_server PRIVATE ws2_32 mswsock bcrypt)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(raajdoot_server PRIVATE Threads::Threads dl)
endif()
