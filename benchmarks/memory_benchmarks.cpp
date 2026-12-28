#include "benchmarks.hpp"
#include "book_layout.hpp"
#include "scenarios.hpp"

#include <benchmark/benchmark.h>

#include <cstddef>
#include <string>

#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

// Memory of a resting book. This measures bytes, not time.

namespace bench {

#ifdef __APPLE__

namespace {

// Bytes that the program has allocated and not freed. This includes what the
// allocator adds when it rounds a request up.
std::size_t allocatedBytes() {
    malloc_statistics_t statistics{};
    malloc_zone_statistics(nullptr, &statistics);  // nullptr: all zones together
    return statistics.size_in_use;
}

void measureMemory(benchmark::State& state, BookShape shape) {
    InsertScenario scenario{shape};  // only used for its book
    std::size_t bytes = 0;
    for (auto _ : state) {
        const std::size_t before = allocatedBytes();
        scenario.buildBook();
        bytes = allocatedBytes() - before;
    }
    const auto orders = static_cast<double>(shape.orders);
    state.counters["depth_target"] = orders;
    state.counters["levels_per_side"] = static_cast<double>(shape.levelsPerSide);
    state.counters["book_bytes"] = static_cast<double>(bytes);
    state.counters["bytes_per_order"] = static_cast<double>(bytes) / orders;
}

void registerMemory(BookShape shape) {
    benchmark::RegisterBenchmark(
        "Memory/" + std::to_string(shape.orders) +
            "/levels:" + std::to_string(shape.levelsPerSide),
        [shape](benchmark::State& state) { measureMemory(state, shape); })
        ->Iterations(1)  // a second book would replace the first and measure no difference
        ->Repetitions(1);
}

}  // namespace

void registerMemoryBenchmarks() {
    for (const std::size_t size : bookSizes) {
        registerMemory(standardShape(size));
    }
    for (const BookShape& shape : levelSweepShapes) {
        if (shape.levelsPerSide != standardShape(shape.orders).levelsPerSide) {
            registerMemory(shape);
        }
    }
    for (const BookShape& shape : depthSweepShapes) {
        if (shape.orders != 100'000 && shape.orders != 1'000'000) {  // measured above
            registerMemory(shape);
        }
    }
}

#else

void registerMemoryBenchmarks() {}  // only written for the allocator of macOS

#endif

}  // namespace bench
