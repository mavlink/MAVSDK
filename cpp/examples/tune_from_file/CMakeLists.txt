cmake_minimum_required(VERSION 3.10.2)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(tune_from_file)

add_executable(tune_from_file
    tune_from_file.cpp
)

find_package(MAVSDK REQUIRED)

target_link_libraries(tune_from_file
    MAVSDK::mavsdk
)

if(NOT MSVC)
    add_compile_options(tune_from_file PRIVATE -Wall -Wextra)
else()
    add_compile_options(tune_from_file PRIVATE -W2)
endif()
