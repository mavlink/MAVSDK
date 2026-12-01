cmake_minimum_required(VERSION 3.10.2)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(param_validation)

find_package(MAVSDK REQUIRED)
find_package(nlohmann_json REQUIRED)

add_executable(param_validation
    param_validation.cpp
)

target_link_libraries(param_validation
    PRIVATE
    MAVSDK::mavsdk
    nlohmann_json::nlohmann_json
)

if(NOT MSVC)
    target_compile_options(param_validation PRIVATE -Wall -Wextra)
else()
    target_compile_options(param_validation PRIVATE -W2)
endif()
