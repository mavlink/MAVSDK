include(ProcessorCount)

option(SUPERBUILD_SKIP_UNCHANGED "Don't rebuild dependencies that are already installed and have not changed" OFF)

# Hash of everything that affects the build of a dependency, including the
# dependencies that it is built against.
function(hash_target OUTPUT TARGET_NAME)
    cmake_parse_arguments(ARG "" "" "ARGS;DEPENDS" ${ARGN})

    file(GLOB_RECURSE FILES RELATIVE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/${TARGET_NAME}/*")
    list(APPEND FILES "cmake/build_target.cmake")
    list(SORT FILES)

    set(CONTENT
        "${ARG_ARGS}"
        "${CMAKE_GENERATOR} ${CMAKE_GENERATOR_PLATFORM} ${CMAKE_BUILD_TYPE}"
        "${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR} ${CMAKE_SIZEOF_VOID_P}"
        "${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}"
        "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
        "${PLATFORM} ${DEPLOYMENT_TARGET} ${ENABLE_STRICT_TRY_COMPILE}"
        "$ENV{CFLAGS} $ENV{CXXFLAGS} $ENV{LDFLAGS} $ENV{MACOSX_DEPLOYMENT_TARGET}"
    )

    foreach(FILE ${FILES})
        file(SHA256 "${PROJECT_SOURCE_DIR}/${FILE}" FILE_HASH)
        list(APPEND CONTENT "${FILE} ${FILE_HASH}")
    endforeach()

    if(CMAKE_TOOLCHAIN_FILE AND EXISTS "${CMAKE_TOOLCHAIN_FILE}")
        file(SHA256 "${CMAKE_TOOLCHAIN_FILE}" FILE_HASH)
        list(APPEND CONTENT "toolchain ${FILE_HASH}")
    endif()

    foreach(DEPENDENCY ${ARG_DEPENDS})
        set(STAMP "${DEPS_INSTALL_PATH}/.stamps/${DEPENDENCY}")
        if(EXISTS "${STAMP}")
            file(READ "${STAMP}" DEPENDENCY_HASH)
            list(APPEND CONTENT "${DEPENDENCY} ${DEPENDENCY_HASH}")
        endif()
    endforeach()

    string(SHA256 HASH "${CONTENT}")
    set(${OUTPUT} "${HASH}" PARENT_SCOPE)
endfunction()

# build_target(<name> [ARGS <cmake args>...] [DEPENDS <names>...])
#
# DEPENDS has to list all dependencies that <name> uses, otherwise it is not
# rebuilt with SUPERBUILD_SKIP_UNCHANGED when one of them changes.
function(build_target TARGET_NAME)
    cmake_parse_arguments(ARG "" "" "ARGS;DEPENDS" ${ARGN})

    set(STAMP "${DEPS_INSTALL_PATH}/.stamps/${TARGET_NAME}")
    hash_target(TARGET_HASH ${TARGET_NAME} ${ARGN})

    if(SUPERBUILD_SKIP_UNCHANGED AND EXISTS "${STAMP}")
        file(READ "${STAMP}" INSTALLED_HASH)
        if(INSTALLED_HASH STREQUAL TARGET_HASH)
            message(STATUS "${TARGET_NAME} has not changed, skipping it")
            return()
        endif()
    endif()

    # An interrupted build must not look like it is complete.
    file(REMOVE "${STAMP}")

    set(TARGET_SOURCE_DIR "${PROJECT_SOURCE_DIR}/${TARGET_NAME}")
    set(TARGET_BINARY_DIR "${DEPS_BUILD_PATH}/${TARGET_NAME}")
    set(TARGET_INSTALL_DIR "${DEPS_INSTALL_PATH}")

    file(MAKE_DIRECTORY ${TARGET_BINARY_DIR})

    if(DEFINED CMAKE_GENERATOR_PLATFORM AND NOT "${CMAKE_GENERATOR_PLATFORM}" STREQUAL "")
        set(PLATFORM_ARGUMENT "-A${CMAKE_GENERATOR_PLATFORM}")
    endif()

    execute_process(
        COMMAND ${CMAKE_COMMAND}
            "-G${CMAKE_GENERATOR}"
            "${PLATFORM_ARGUMENT}"
            "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
            "-DCMAKE_TOOLCHAIN_FILE:PATH=${CMAKE_TOOLCHAIN_FILE}"
            "-DCMAKE_INSTALL_PREFIX:PATH=${TARGET_INSTALL_DIR}"
            "-DCMAKE_PREFIX_PATH:PATH=${CMAKE_PREFIX_PATH}"
            "-DPLATFORM=${PLATFORM}" # for iOS toolchain
            "-DDEPLOYMENT_TARGET=${DEPLOYMENT_TARGET}" # for iOS toolchain
            "-DENABLE_STRICT_TRY_COMPILE=${ENABLE_STRICT_TRY_COMPILE}" # for iOS toolchain
            ${ARG_ARGS}
            "${TARGET_SOURCE_DIR}"
        WORKING_DIRECTORY "${TARGET_BINARY_DIR}"
        RESULT_VARIABLE CONFIGURE_FAILED
    )

    if(${CONFIGURE_FAILED})
        message(FATAL_ERROR "${TARGET_SOURCE_DIR} failed to configure!")
    endif()

    ProcessorCount(NUM_PROCS)
    if(NUM_PROCS EQUAL 0)
        set(NUM_PROCS 4)
    endif()
    set(ENV{MAKEFLAGS} -j${NUM_PROCS})

    if(MSVC)
        # MSBuild ignores MAKEFLAGS. Build projects in parallel, including the nested
        # ExternalProject builds, and compile the files within a project in parallel.
        set(ENV{CMAKE_BUILD_PARALLEL_LEVEL} ${NUM_PROCS})
        string(FIND "$ENV{CL}" "/MP" CL_HAS_MP)
        if(CL_HAS_MP EQUAL -1)
            set(ENV{CL} "/MP $ENV{CL}")
        endif()

        execute_process(COMMAND ${CMAKE_COMMAND} --build . --config ${CMAKE_BUILD_TYPE}
            WORKING_DIRECTORY ${TARGET_BINARY_DIR}
            RESULT_VARIABLE BUILD_FAILED
        )
    else()
        execute_process(COMMAND ${CMAKE_COMMAND} --build .
            WORKING_DIRECTORY ${TARGET_BINARY_DIR}
            RESULT_VARIABLE BUILD_FAILED
        )
    endif()

    if(${BUILD_FAILED})
        message(FATAL_ERROR "${TARGET_BINARY_DIR} failed to build!")
    endif()

    file(WRITE "${STAMP}" "${TARGET_HASH}")
endfunction()
