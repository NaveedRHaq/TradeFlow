cmake_minimum_required(VERSION 3.16)

project(tradeflow VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TRADEFLOW_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(TRADEFLOW_BUILD_BENCHMARKS "Build the benchmarks (Release only, downloads Google Benchmark)" OFF)
option(TRADEFLOW_BUILD_PROFILING "Build the profiling workloads (Release only, macOS only)" OFF)

# Build flags shared by the library and every test. An INTERFACE library has no
# source files; it only passes these flags to the targets that link to it.
add_library(tradeflow_build_flags INTERFACE)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")  # also matches AppleClang
    target_compile_options(tradeflow_build_flags INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Werror                # treat every warning as an error
        -Wshadow               # a variable hides another with the same name
        -Wconversion           # implicit conversion that may lose data
        -Wsign-conversion      # implicit signed/unsigned conversion
        -Wold-style-cast       # (int)x instead of static_cast<int>(x)
        -Wnon-virtual-dtor     # virtual functions but no virtual destructor
        -Woverloaded-virtual   # a function hides a virtual one from its base class
    )

    if(TRADEFLOW_SANITIZE)
        target_compile_options(tradeflow_build_flags INTERFACE
            -fsanitize=address,undefined
            -fno-sanitize-recover=all   # stop at the first problem so ctest fails
            -fno-omit-frame-pointer     # readable stack traces
        )
        target_link_options(tradeflow_build_flags INTERFACE
            -fsanitize=address,undefined
        )
    endif()
elseif(TRADEFLOW_SANITIZE)
    message(FATAL_ERROR "TRADEFLOW_SANITIZE needs GCC or Clang")
endif()

add_library(tradeflow
    src/order.cpp
    src/price_level.cpp
    src/order_book.cpp
    src/trade_history.cpp
)
target_include_directories(tradeflow
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(tradeflow PRIVATE tradeflow_build_flags)

enable_testing()

# tradeflow_add_test(order) builds tests/order_test.cpp and adds ctest entry "order".
function(tradeflow_add_test name)
    add_executable(${name}_test tests/${name}_test.cpp)
    target_link_libraries(${name}_test PRIVATE tradeflow tradeflow_build_flags)
    add_test(NAME ${name} COMMAND ${name}_test)
endfunction()

tradeflow_add_test(order)
tradeflow_add_test(price_level)
tradeflow_add_test(order_book)
tradeflow_add_test(trade_history)
tradeflow_add_test(randomized_order_book)

if(TRADEFLOW_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
if(TRADEFLOW_BUILD_PROFILING)
    add_subdirectory(profiling)
endif()
