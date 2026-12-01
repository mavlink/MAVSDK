cmake_minimum_required(VERSION 3.22.1)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(STATUS "CMAKE_BUILD_TYPE is not set, so this build is unoptimized. "
                   "Pass -DCMAKE_BUILD_TYPE=RelWithDebInfo for a release build.")
endif()

option(SUPERBUILD "Build dependencies" ON)
option(BUILD_MAVSDK_SERVER "Build mavsdk_server" OFF)
option(BUILD_WITH_PROTO_REFLECTION "Build mavsdk_server with proto reflection" OFF)
option(BUILD_SHARED_LIBS "Build core as shared libraries instead of static ones" ON)
option(MAVLINK_DIALECT "MAVLink dialect. Default: ardupilotmega" "ardupilotmega")
option(BUILD_TESTING "Build tests" ON)
option(BUILD_FUZZ_TESTS "Build fuzz tests with libfuzzer" OFF)
option(BUILD_WITHOUT_CURL "Build without CURL" OFF)

message("Using cmake version: ${CMAKE_VERSION}")

if (NOT MAVLINK_DIALECT)
    set(MAVLINK_DIALECT "ardupilotmega")
endif()

set(MAVSDK_VERSION "" CACHE STRING "Version to use instead of git describe, e.g. v4.3.0")

if (MAVSDK_VERSION)
    set(VERSION_STR "${MAVSDK_VERSION}")
else()
    execute_process(
        COMMAND git describe --abbrev=8 --dirty --always --tags
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE VERSION_STR
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE GITVER
    )

    if (NOT GITVER EQUAL "0")
        message(STATUS "No git version found. Falling back to empty version no")
        set(VERSION_STR "0.0.0")
    endif()
endif()

message(STATUS "Version: ${VERSION_STR}")
STRING(REGEX REPLACE v\([0-9]+\).[0-9]+.[0-9]+.*$ \\1 MAVSDK_VERSION_MAJOR "${VERSION_STR}")
STRING(REGEX REPLACE v[0-9]+.\([0-9]+\).[0-9]+.*$ \\1 MAVSDK_VERSION_MINOR "${VERSION_STR}")
STRING(REGEX REPLACE v[0-9]+.[0-9]+.\([0-9]+\).*$ \\1 MAVSDK_VERSION_PATCH "${VERSION_STR}")

message(STATUS "Version major: ${MAVSDK_VERSION_MAJOR}")
message(STATUS "Version minor: ${MAVSDK_VERSION_MINOR}")
message(STATUS "Version patch: ${MAVSDK_VERSION_PATCH}")

set(MAVSDK_SOVERSION_STRING ${MAVSDK_VERSION_MAJOR})
set(MAVSDK_VERSION_STRING ${MAVSDK_VERSION_MAJOR}.${MAVSDK_VERSION_MINOR}.${MAVSDK_VERSION_PATCH})

set(MAVLINK_XML_PATH "" CACHE PATH "Where the mavlink xml files are located.")

project(mavsdk_superbuild)


if (BUILD_BACKEND)
    message(FATAL_ERROR "The argument BUILD_BACKEND has been replaced by BUILD_MAVSDK_SERVER. To build mavsdk_server, use -DBUILD_MAVSDK_SERVER=ON.")
endif()

set(DEPS_BUILD_PATH "${PROJECT_BINARY_DIR}/third_party" CACHE PATH "Install path for the dependencies. Ignored if SUPERBUILD=OFF.")
set(DEPS_INSTALL_PATH "${DEPS_BUILD_PATH}/install" CACHE PATH "Install path for the dependencies. Ignored if SUPERBUILD=OFF.")

include(GNUInstallDirs)

add_subdirectory(third_party)
add_subdirectory(src)
