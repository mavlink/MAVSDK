cmake_minimum_required(VERSION 3.10.2)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(remote_id)

add_executable(remote_id
    remote_id.cpp
)

find_package(MAVSDK REQUIRED)

target_link_libraries(remote_id
    MAVSDK::mavsdk
)

if(NOT MSVC)
    add_compile_options(remote_id PRIVATE -Wall -Wextra)
else()
    add_compile_options(remote_id PRIVATE -W2)
endif()
