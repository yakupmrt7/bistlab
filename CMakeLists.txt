cmake_minimum_required(VERSION 3.25)

project(bistlab
  VERSION 0.1.0
  DESCRIPTION "BIST-style low-latency trading research repo"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(BISTLAB_BUILD_TESTS "Build unit tests" ON)
option(BISTLAB_BUILD_BENCHMARKS "Build benchmarks" ON)
option(BISTLAB_WERROR "Treat warnings in bistlab targets as errors" ON)
option(BISTLAB_CLANG_TIDY "Run clang-tidy on bistlab targets during the build" OFF)
option(BISTLAB_BUILD_SANITIZER_SELFTEST
  "Build deliberately buggy programs for scripts/sanitizer_selftest.sh (never enable in CI/default builds)" OFF)
set(BISTLAB_SANITIZE "" CACHE STRING
  "Sanitizers for ALL targets incl. dependencies: '' | 'address;undefined' | 'thread'")

# Order matters: sanitizer flags must be set before dependencies are fetched so
# GoogleTest/Benchmark are instrumented too (required for meaningful TSan runs).
include(Sanitizers)
include(Dependencies)
include(ProjectOptions)

find_package(Threads REQUIRED)

add_subdirectory(src)
add_subdirectory(tools)

if(BISTLAB_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(BISTLAB_BUILD_BENCHMARKS)
  add_subdirectory(bench)
endif()

if(BISTLAB_BUILD_SANITIZER_SELFTEST)

  add_subdirectory(tests/sanitizer_selftest)
endif()
