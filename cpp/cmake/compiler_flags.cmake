if(MINGW)
    add_definitions(-DWINDOWS -DMINGW)
endif()

if(MSVC)
    add_definitions(-DWINDOWS -D_USE_MATH_DEFINES -DNOMINMAX -DWIN32_LEAN_AND_MEAN)
    set(warnings "-W2 -wd4251")
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

    # Needed by gRPC headers
    add_definitions(-D_WIN32_WINNT=0x0600)

    # Needed by big auto-generated grpc/protobuf header files
    add_definitions(-bigobj)

    # Enable UTF-8 support (required by fmtlib Unicode features)
    add_compile_options(/utf-8)

    # MSBuild only parallelizes across projects, so without this the files of
    # one library are compiled one after the other.
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        add_compile_options(/MP)
    endif()

    if(NOT BUILD_SHARED_LIBS)
        add_definitions(-DCURL_STATICLIB)
    endif()
else()
    # We are not using exceptions to make it easier to write wrappers.
    if (MINGW)
        set(warnings "-Wall -Wextra -Wshadow -Wno-strict-aliasing -Wold-style-cast -Wdouble-promotion")
    else()
        add_definitions(-fno-exceptions)
        set(warnings "-Wall -Wextra -Wshadow -Wno-strict-aliasing -Wold-style-cast -Wdouble-promotion -Wformat=2 -Wno-address-of-packed-member")
    endif()



    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 5)
            set(warnings "${warnings} -Wno-shadow -Wno-effc++")
        endif()
        if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER 6)
            set(warnings "${warnings} -Wduplicated-cond -Wnull-dereference")
        endif()
        if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER 7)
            set(warnings "${warnings} -Wduplicated-branches -Wno-psabi")
        endif()

        if(NOT CMAKE_CXX_COMPILER_VERSION VERSION_GREATER 5)
            set(warnings "${warnings} -Wno-missing-field-initializers")
        endif()

        set(warnings "${warnings} -Wlogical-op")

        # MAVLink warnings
        set(warnings "${warnings} -Wno-address-of-packed-member")

    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        set(warnings "${warnings} -Wno-missing-braces -Wno-unused-lambda-capture")
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
        set(warnings "${warnings} -Wno-missing-braces -Wno-unused-parameter -Wno-unused-lambda-capture")
    endif()

    # Otherwise tinyxml2 complains.
    set(warnings "${warnings} -Wno-old-style-cast")

    set(warnings "${warnings} -Wno-double-promotion -Wno-sign-compare")
endif()

if(APPLE)
    add_definitions("-DAPPLE")
endif()

if(IOS)
    add_definitions("-DIOS")
endif()

if(ANDROID)
    add_definitions("-DANDROID")
endif()

if(UNIX AND NOT APPLE)
    add_definitions("-DLINUX")
endif()

if(WERROR)
    if(MSVC)
        set(warnings "${warnings} /WX")
    else()
        set(warnings "${warnings} -Werror")
    endif()
endif()

if(ASAN)
    set(CMAKE_C_FLAGS "-fsanitize=address ${CMAKE_C_FLAGS}")
    set(CMAKE_CXX_FLAGS "-fsanitize=address ${CMAKE_CXX_FLAGS}")
endif()

if(UBSAN)
    set(CMAKE_C_FLAGS "-fsanitize=undefined ${CMAKE_C_FLAGS}")
    set(CMAKE_CXX_FLAGS "-fsanitize=undefined ${CMAKE_CXX_FLAGS}")
endif()

if(LSAN)
    set(CMAKE_C_FLAGS "-fsanitize=leak ${CMAKE_C_FLAGS}")
    set(CMAKE_CXX_FLAGS "-fsanitize=leak ${CMAKE_CXX_FLAGS}")
endif()

if(TSAN)
    set(CMAKE_C_FLAGS "-fsanitize=thread -fsanitize-ignorelist=${PROJECT_SOURCE_DIR}/../tools/fsanitize-ignorelist.txt ${CMAKE_C_FLAGS}")
    set(CMAKE_CXX_FLAGS "-fsanitize=thread -fsanitize-ignorelist=${PROJECT_SOURCE_DIR}/../tools/fsanitize-ignorelist.txt ${CMAKE_CXX_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=thread")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -fsanitize=thread")
endif()

# Without atomic counters, the threads corrupt them, and they can even end up negative.
set(CMAKE_CXX_FLAGS_COVERAGE "${CMAKE_CXX_FLAGS_COVERAGE} --coverage -fprofile-update=atomic")
set(CMAKE_EXE_LINKER_FLAGS_COVERAGE "${CMAKE_EXE_LINKER_FLAGS_COVERAGE} --coverage")
set(CMAKE_LINKER_FLAGS_COVERAGE "${CMAKE_LINKER_FLAGS_COVERAGE} --coverage")
