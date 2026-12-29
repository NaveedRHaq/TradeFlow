#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Replaces operator new and delete in the programs that link allocation_log.cpp, to
// count allocations. Works for the engine too, without changing it.

namespace profiling {

struct AllocationLog {
    static constexpr std::size_t largeBytes = 1'000'000;

    std::uint64_t allocations{0};
    std::uint64_t frees{0};
    std::uint64_t requestedBytes{0};
    std::uint64_t receivedBytes{0};  // malloc rounds up
    std::uint64_t freedBytes{0};     // also rounded up

    // Blocks in use, by received size: index 1 is 16 bytes, index 2 is 32 bytes, ...
    std::array<std::int64_t, 9> smallBlocks{};

    // Time for blocks of at least `largeBytes`.
    double allocateNanoseconds{0};
    double touchNanoseconds{0};
    double freeNanoseconds{0};
};

extern AllocationLog allocationLog;
extern bool allocationLogEnabled;

// Writes to every page of a large block before the program gets it. This moves the
// work that macOS does for new pages out of the code that uses the block.
extern bool touchLargeBlocks;

}  // namespace profiling
