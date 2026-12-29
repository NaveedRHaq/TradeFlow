# Optional profiling workloads. Only used when TRADEFLOW_BUILD_PROFILING is ON.

if(NOT APPLE)
    message(FATAL_ERROR "The profiling workloads use macOS functions.")
endif()
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release" OR TRADEFLOW_SANITIZE)
    message(FATAL_ERROR
        "TRADEFLOW_BUILD_PROFILING needs a Release build without sanitizers. "
        "Use profiling/build.sh, which also adds debug symbols.")
endif()

add_library(profiling_common STATIC
    measure.cpp
    mirror_book.cpp
    order_flow.cpp
)
target_link_libraries(profiling_common PUBLIC tradeflow PRIVATE tradeflow_build_flags)

function(tradeflow_add_profile name)
    add_executable(${name} ${name}.cpp ${ARGN})
    target_link_libraries(${name} PRIVATE profiling_common tradeflow_build_flags)
    # dsymutil collects the debug symbols in one place, where the profilers find them.
    # The signature allows Instruments to look inside the program, as in Xcode's own debug
    # builds. Without it, the Allocations instrument waits forever.
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND dsymutil $<TARGET_FILE:${name}>
        COMMAND codesign --force --sign - --entitlements
                ${CMAKE_CURRENT_SOURCE_DIR}/debug.entitlements $<TARGET_FILE:${name}>)
endfunction()

tradeflow_add_profile(cancel_profile)
tradeflow_add_profile(cancel_steps)
tradeflow_add_profile(memory_latency)
tradeflow_add_profile(memory_layout allocation_log.cpp)
tradeflow_add_profile(snapshot_profile allocation_log.cpp)
tradeflow_add_profile(history_profile allocation_log.cpp)
