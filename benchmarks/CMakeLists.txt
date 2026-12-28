# Optional benchmarks. Only used when TRADEFLOW_BUILD_BENCHMARKS is ON.

# Timings from an unoptimised or sanitized build are misleading, so refuse them.
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    message(FATAL_ERROR
        "TRADEFLOW_BUILD_BENCHMARKS needs a Release build, but CMAKE_BUILD_TYPE is "
        "\"${CMAKE_BUILD_TYPE}\". Configure with -DCMAKE_BUILD_TYPE=Release.")
endif()
if(TRADEFLOW_SANITIZE)
    message(FATAL_ERROR
        "TRADEFLOW_BUILD_BENCHMARKS cannot be combined with TRADEFLOW_SANITIZE: "
        "sanitizers make the code several times slower. Use a separate build directory.")
endif()

include(FetchContent)

if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)  # extracted files get the time of extraction
endif()

# These variables only exist in this directory and below.
set(BENCHMARK_ENABLE_TESTING OFF)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF)
set(BENCHMARK_ENABLE_INSTALL OFF)
set(BENCHMARK_INSTALL_DOCS OFF)
set(BENCHMARK_INSTALL_TOOLS OFF)
set(BENCHMARK_ENABLE_WERROR OFF)

FetchContent_Declare(googlebenchmark
    URL https://github.com/google/benchmark/archive/refs/tags/v1.10.0.tar.gz
    URL_HASH SHA256=acc5c7c0fbed855c4aaa2d7c3c36fb82b0c15c28f4e151e3f679c2fc0aa404af
)
FetchContent_MakeAvailable(googlebenchmark)

add_executable(tradeflow_benchmarks
    main.cpp
    book_layout.cpp
    history_benchmarks.cpp
    latency.cpp
    measure.cpp
    memory_benchmarks.cpp
    operations.cpp
    order_benchmarks.cpp
    scenarios.cpp
    snapshot_benchmarks.cpp
)
target_link_libraries(tradeflow_benchmarks PRIVATE
    tradeflow
    tradeflow_build_flags  # the strict warnings apply to our code only
    benchmark::benchmark
)
