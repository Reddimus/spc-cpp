cmake_minimum_required(VERSION 3.28...3.31)

# Reconfigure incremental builds when the header changes the project version.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/include/spc/version.hpp)

# include/spc/version.hpp holds the version, so builds without CMake get it too.
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/include/spc/version.hpp spc_version_lines
    REGEX "^#define SPC_VERSION_(MAJOR|MINOR|PATCH) [0-9]+$")
foreach(line IN LISTS spc_version_lines)
    string(REGEX MATCH "SPC_VERSION_([A-Z]+) ([0-9]+)" _ "${line}")
    set(spc_version_${CMAKE_MATCH_1} ${CMAKE_MATCH_2})
endforeach()
project(spc-cpp
    VERSION ${spc_version_MAJOR}.${spc_version_MINOR}.${spc_version_PATCH}
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Tests, examples, and install rules default on only for a top-level build,
# so a FetchContent consumer gets just the libraries.
option(SPC_BUILD_TESTS "Build the unit tests" ${PROJECT_IS_TOP_LEVEL})
option(SPC_BUILD_EXAMPLES "Build the examples" ${PROJECT_IS_TOP_LEVEL})
option(SPC_INSTALL "Generate install and package-config rules" ${PROJECT_IS_TOP_LEVEL})
option(SPC_BUILD_CLI "Build the spc-outlook command" OFF)
# Off even at top level, since it fetches Google Benchmark. Never installed.
option(SPC_BUILD_BENCHMARKS "Build the benchmarks" OFF)
# Off by default: libFuzzer requires Clang. Never installed.
option(SPC_BUILD_FUZZERS "Build libFuzzer targets (requires Clang)" OFF)
# Off by default: LTO puts compiler-specific bitcode in the static libraries,
# which a consumer on another compiler or version cannot link.
option(SPC_ENABLE_LTO "Enable link-time optimization for Release builds" OFF)
option(SPC_ENABLE_CLANG_TIDY "Run clang-tidy while compiling the libraries" OFF)
option(SPC_WARNINGS_AS_ERRORS "Treat project warnings as errors" OFF)
option(SPC_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(SPC_ENABLE_THREAD_SANITIZER "Enable ThreadSanitizer" OFF)
option(SPC_ENABLE_COVERAGE "Enable gcov coverage instrumentation" OFF)

if(SPC_ENABLE_CLANG_TIDY)
    find_program(SPC_CLANG_TIDY_EXECUTABLE NAMES clang-tidy REQUIRED)
endif()

# Warnings for any project target.
function(spc_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 $<$<BOOL:${SPC_WARNINGS_AS_ERRORS}>:/WX>)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic
            $<$<BOOL:${SPC_WARNINGS_AS_ERRORS}>:-Werror>)
    endif()
endfunction()

# Warnings plus clang-tidy, for the libraries.
function(spc_configure_target target)
    spc_set_warnings(${target})
    set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(SPC_ENABLE_CLANG_TIDY)
        set_property(TARGET ${target} PROPERTY CXX_CLANG_TIDY
            "${SPC_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*")
    endif()
endfunction()

if(SPC_ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT SPC_LTO_SUPPORTED OUTPUT SPC_LTO_ERROR)
    if(SPC_LTO_SUPPORTED)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    else()
        message(WARNING "LTO not supported: ${SPC_LTO_ERROR}")
    endif()
endif()

if(SPC_ENABLE_SANITIZERS AND SPC_ENABLE_THREAD_SANITIZER)
    message(FATAL_ERROR "AddressSanitizer and ThreadSanitizer need separate builds")
endif()
if((SPC_ENABLE_SANITIZERS OR SPC_ENABLE_THREAD_SANITIZER OR SPC_ENABLE_COVERAGE) AND MSVC)
    message(FATAL_ERROR "Sanitizer and coverage options support GCC and Clang only")
endif()
if(SPC_BUILD_BENCHMARKS AND (SPC_ENABLE_SANITIZERS OR SPC_ENABLE_THREAD_SANITIZER))
    message(FATAL_ERROR "SPC_BUILD_BENCHMARKS cannot be combined with sanitizers: the "
        "benchmarks replace operator new and delete, as the sanitizer runtimes do")
endif()
if(SPC_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
endif()
if(SPC_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR MSVC)
        message(FATAL_ERROR "SPC_BUILD_FUZZERS requires LLVM Clang with libFuzzer")
    endif()
    if(SPC_ENABLE_THREAD_SANITIZER)
        message(FATAL_ERROR "SPC_BUILD_FUZZERS cannot be combined with ThreadSanitizer")
    endif()
    if(SPC_BUILD_BENCHMARKS)
        message(FATAL_ERROR "SPC_BUILD_FUZZERS cannot be combined with SPC_BUILD_BENCHMARKS")
    endif()
    add_compile_options(-fsanitize=fuzzer-no-link)
    add_link_options(-fsanitize=fuzzer-no-link)
endif()
if(SPC_ENABLE_THREAD_SANITIZER)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
endif()
if(SPC_ENABLE_COVERAGE)
    add_compile_options(--coverage)
    add_link_options(--coverage)
endif()

# 7.85 added CURLOPT_PROTOCOLS_STR, which keeps the transport on http and https,
# and 7.86 made curl/header.h's functions extern "C", so C++ can link them.
find_package(CURL 7.86 REQUIRED)
find_package(Threads REQUIRED)

include(FetchContent)

# Every fetched dependency is pinned by archive hash, so a moved tag cannot
# change what builds, and an archive downloads faster than a clone.

# Glaze reads SPC's loosely shaped JSON. It is a private build dependency: no
# installed header includes it.
if(NOT TARGET glaze::glaze)
    if(CMAKE_VERSION VERSION_LESS 3.31)
        set(spc_glaze_options SOURCE_SUBDIR include)
    else()
        set(spc_glaze_options SYSTEM)
    endif()
    FetchContent_Declare(
        glaze
        URL https://github.com/stephenberry/glaze/archive/refs/tags/v9.1.0.tar.gz
        URL_HASH SHA256=55f8a675397c505f9bee6c160e1c26b0085868f185d04d7a7727531fdbff4bd4
        ${spc_glaze_options}
    )
    FetchContent_MakeAvailable(glaze)
endif()
if(CMAKE_VERSION VERSION_LESS 3.31 AND NOT TARGET glaze::glaze)
    add_library(glaze::glaze INTERFACE IMPORTED GLOBAL)
    target_include_directories(glaze::glaze SYSTEM INTERFACE "${glaze_SOURCE_DIR}/include")
    target_compile_features(glaze::glaze INTERFACE cxx_std_23)
    if(MSVC)
        target_compile_options(glaze::glaze INTERFACE
            "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/Zc:preprocessor;/permissive-;/Zc:lambda>")
    else()
        target_compile_options(glaze::glaze INTERFACE $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-missing-braces>)
    endif()
endif()

add_subdirectory(src)

set(spc_version_header "${PROJECT_SOURCE_DIR}/include/spc/version.hpp")
set(spc_build_version "${PROJECT_VERSION}")
if(NOT "${SPC_PREVIEW_SHA}" STREQUAL "")
    string(LENGTH "${SPC_PREVIEW_SHA}" sha_length)
    if(NOT sha_length EQUAL 40 OR NOT SPC_PREVIEW_SHA MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR "SPC_PREVIEW_SHA must be a full lowercase Git commit ID")
    endif()
    string(APPEND spc_build_version "-preview.g${SPC_PREVIEW_SHA}")
    file(READ "${spc_version_header}" header)
    set(spc_version_header "${PROJECT_BINARY_DIR}/preview/spc/version.hpp")
    file(CONFIGURE OUTPUT "${spc_version_header}"
        CONTENT "#define SPC_VERSION_STRING \"@spc_build_version@\"\n@header@" @ONLY)
    target_include_directories(spc_core BEFORE PUBLIC $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/preview>)
endif()

if(SPC_BUILD_CLI)
    add_executable(spc-outlook src/main.cpp src/cli.cpp)
    target_link_libraries(spc-outlook PRIVATE spc::spc)
    spc_set_warnings(spc-outlook)
    if(SPC_INSTALL AND NOT SPC_BUILD_FUZZERS)
        install(TARGETS spc-outlook RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endif()

if(SPC_BUILD_TESTS)
    FetchContent_Declare(
        googletest # v1.18.0
        EXCLUDE_FROM_ALL
        URL https://github.com/google/googletest/archive/063de7e9578f82b369302001269680b4b1553359.tar.gz
        URL_HASH SHA256=623fe05d283020f37a579a8985ba338091ac7229da62b5591ff40acdf05b95e2
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
    enable_testing()
    add_subdirectory(tests)
endif()

if(SPC_BUILD_BENCHMARKS)
    FetchContent_Declare(
        benchmark # v1.10.0
        URL https://github.com/google/benchmark/archive/a6b4a9f00b36c19af9997d68a1cf6e0b5b3d032c.tar.gz
        URL_HASH SHA256=1e34f52437882bfe010f955580e77a19b4fb0a702ef678609b509a834296075c
        SYSTEM
        EXCLUDE_FROM_ALL
    )
    set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(benchmark)
    add_subdirectory(benchmarks)
endif()

if(SPC_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(SPC_BUILD_FUZZERS)
    add_subdirectory(tests/fuzz)
endif()

if(SPC_INSTALL AND NOT SPC_BUILD_FUZZERS)
    set(SPC_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/spc")

    install(TARGETS spc_core spc_http spc_models spc_api spc
        EXPORT spcTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )
    install(DIRECTORY include/spc DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} PATTERN version.hpp EXCLUDE)
    install(FILES "${spc_version_header}" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/spc)
    install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/spc-cpp)
    # The static libraries contain compiled Glaze code, so ship its license.
    # A packaged Glaze, found instead of fetched, ships its own.
    if(glaze_SOURCE_DIR)
        install(FILES ${glaze_SOURCE_DIR}/LICENSE
            DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/spc-cpp
            RENAME glaze-LICENSE
        )
    endif()

    configure_package_config_file(
        ${PROJECT_SOURCE_DIR}/cmake/spcConfig.cmake.in
        ${PROJECT_BINARY_DIR}/spcConfig.cmake
        INSTALL_DESTINATION ${SPC_INSTALL_CMAKEDIR}
    )
    # Minor releases may break the API while the major version is 0.
    write_basic_package_version_file(
        ${PROJECT_BINARY_DIR}/spcConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMinorVersion
    )
    export(EXPORT spcTargets
        FILE ${PROJECT_BINARY_DIR}/spcTargets.cmake
        NAMESPACE spc::
    )
    install(EXPORT spcTargets
        FILE spcTargets.cmake
        NAMESPACE spc::
        DESTINATION ${SPC_INSTALL_CMAKEDIR}
    )
    install(FILES
        ${PROJECT_BINARY_DIR}/spcConfig.cmake
        ${PROJECT_BINARY_DIR}/spcConfigVersion.cmake
        DESTINATION ${SPC_INSTALL_CMAKEDIR}
    )
endif()
