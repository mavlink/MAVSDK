cmake_minimum_required(VERSION 3.10.2)

project(third_party)

include(cmake/build_target.cmake)

list(APPEND CMAKE_PREFIX_PATH "${DEPS_INSTALL_PATH}")
set(CMAKE_PREFIX_PATH ${CMAKE_PREFIX_PATH} PARENT_SCOPE)

if (CMAKE_CROSSCOMPILING)
    list(APPEND CMAKE_FIND_ROOT_PATH "${DEPS_INSTALL_PATH}")
    set(CMAKE_FIND_ROOT_PATH ${CMAKE_FIND_ROOT_PATH} PARENT_SCOPE)
endif()

if(SUPERBUILD)
    build_target(fmt)

    set(MAVLINK_HASH "7f40b8ce41941cd35f0b58075f7d5121e637dfb0"
        CACHE STRING "Hash for the MAVLink Repository")
    set(MAVLINK_URL "https://github.com/mavlink/mavlink"
        CACHE STRING "URL for the MAVLink Repository")

    set(LIBMAVLIKE_HASH "1fa194035bf309ddeba3e12890d1c161c790a0b1"
        CACHE STRING "Hash for the libmavlike Repository")
    set(LIBMAVLIKE_URL "https://github.com/julianoes/libmavlike"
        CACHE STRING "URL for the libmavlike Repository")

    build_target(asio)
    build_target(mavlink ARGS
        "-DMAVLINK_DIALECT=${MAVLINK_DIALECT}"
        "-DMAVLINK_URL=${MAVLINK_URL}"
        "-DMAVLINK_HASH=${MAVLINK_HASH}"
    )
    build_target(libevents)
    build_target(picosha2)
    build_target(tinyxml2)
    build_target(libmavlike
        ARGS
            "-DLIBMAVLIKE_URL=${LIBMAVLIKE_URL}"
            "-DLIBMAVLIKE_HASH=${LIBMAVLIKE_HASH}"
        DEPENDS tinyxml2
    )
    build_target(nlohmann_json)
    build_target(liblzma)

    if(NOT BUILD_WITHOUT_CURL)
        if(ANDROID)
            build_target(boringssl)
        else()
            build_target(openssl)
        endif()

        if(NOT IOS)
            build_target(zlib-ng)
        endif()

        build_target(curl DEPENDS openssl boringssl)
    endif()

    if(BUILD_MAVSDK_SERVER)
        if (BUILD_WITHOUT_CURL)
            if(ANDROID)
                build_target(boringssl)
            else()
                build_target(openssl)
            endif()
        endif()

        build_target(cares)
        build_target(absl)
        build_target(protobuf DEPENDS absl zlib-ng)
        build_target(re2 DEPENDS absl)
        build_target(grpc DEPENDS absl boringssl cares openssl protobuf re2 zlib-ng)
    endif()

    if(BUILD_TESTING)
        build_target(gtest)
    endif()

endif()

if(ENABLE_CPPTRACE)
    build_target(cpptrace DEPENDS liblzma zlib-ng)
endif()
