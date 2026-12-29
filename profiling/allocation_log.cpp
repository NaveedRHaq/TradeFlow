#include "allocation_log.hpp"

#include "measure.hpp"

#include <cstdlib>
#include <malloc/malloc.h>
#include <new>

namespace profiling {

AllocationLog allocationLog;
bool allocationLogEnabled = false;
bool touchLargeBlocks = false;

namespace {

void touchPages(void* block, std::size_t bytes) {
    constexpr std::size_t pageBytes = 16'384;
    for (std::size_t i = 0; i < bytes; i += pageBytes) {
        static_cast<volatile char*>(block)[i] = 0;
    }
}

void* allocate(std::size_t bytes) {
    const bool large = bytes >= AllocationLog::largeBytes;
    const auto start = large ? Clock::now() : Clock::time_point{};
    void* block = std::malloc(bytes);
    if (block == nullptr) std::abort();
    if (large) allocationLog.allocateNanoseconds += nanosecondsSince(start);

    if (large && touchLargeBlocks) {
        const auto touchStart = Clock::now();
        touchPages(block, bytes);
        allocationLog.touchNanoseconds += nanosecondsSince(touchStart);
    }

    const std::size_t received = malloc_size(block);
    ++allocationLog.allocations;
    allocationLog.requestedBytes += bytes;
    allocationLog.receivedBytes += received;
    if (received / 16 < allocationLog.smallBlocks.size()) ++allocationLog.smallBlocks[received / 16];
    return block;
}

void release(void* block) {
    const std::size_t received = malloc_size(block);
    ++allocationLog.frees;
    allocationLog.freedBytes += received;
    if (received / 16 < allocationLog.smallBlocks.size()) --allocationLog.smallBlocks[received / 16];

    const bool large = received >= AllocationLog::largeBytes;
    const auto start = large ? Clock::now() : Clock::time_point{};
    std::free(block);
    if (large) allocationLog.freeNanoseconds += nanosecondsSince(start);
}

}  // namespace

}  // namespace profiling

void* operator new(std::size_t bytes) {
    if (profiling::allocationLogEnabled) return profiling::allocate(bytes);
    void* block = std::malloc(bytes);
    if (block == nullptr) std::abort();
    return block;
}

void operator delete(void* block) noexcept {
    if (profiling::allocationLogEnabled && block != nullptr) {
        profiling::release(block);
    } else {
        std::free(block);
    }
}

void operator delete(void* block, std::size_t) noexcept {
    operator delete(block);
}
