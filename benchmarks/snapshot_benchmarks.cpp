#include "benchmarks.hpp"
#include "book_layout.hpp"
#include "latency.hpp"
#include "operations.hpp"
#include "scenarios.hpp"

#include <benchmark/benchmark.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Full L3 snapshots: getSnapshot() copies every resting order.

namespace bench {

namespace {

using tradeflow::OrderBookSnapshot;

void checkSnapshot(const OrderBookSnapshot& snapshot, std::size_t depth) {
    require(snapshot.bids.size() + snapshot.asks.size() == depth,
            "a snapshot does not contain every order");
}

// One snapshot of a small book is too short for the clock, so take several.
std::size_t snapshotsPerIteration(std::size_t depth) {
    return depth <= 1'000 ? 10 : 1;
}

// Large snapshots are slow and need fewer samples to stay practical.
std::size_t snapshotSamples(std::size_t depth) {
    if (depth <= 10'000) return 20'000;
    if (depth <= 100'000) return 10'000;  // just enough for p99.9
    return 300;                           // enough for p95, not for p99
}

void reportCommon(benchmark::State& state, BookShape shape, std::size_t snapshots) {
    const std::size_t depth = shape.orders;
    state.SetItemsProcessed(static_cast<std::int64_t>(snapshots));
    state.counters["orders_copied_per_second"] = benchmark::Counter(
        static_cast<double>(snapshots * depth), benchmark::Counter::kIsRate);
    state.counters["levels_per_side"] = static_cast<double>(shape.levelsPerSide);
    // The book does not change here.
    state.counters["depth_target"] = static_cast<double>(depth);
    state.counters["depth_min"] = static_cast<double>(depth);
    state.counters["depth_max"] = static_cast<double>(depth);
}

void measureThroughput(benchmark::State& state, BookShape shape) {
    const std::size_t depth = shape.orders;
    InsertScenario scenario{shape};  // only used for its book
    scenario.buildBook();
    const tradeflow::OrderBook& book = scenario.book();

    std::int64_t totalTime = 0;
    std::size_t taken = 0;
    for (auto _ : state) {
        std::vector<OrderBookSnapshot> snapshots(snapshotsPerIteration(depth));

        const auto start = Clock::now();
        for (OrderBookSnapshot& snapshot : snapshots) {
            snapshot = book.getSnapshot();
        }
        benchmark::DoNotOptimize(snapshots.data());
        benchmark::ClobberMemory();
        const auto stop = Clock::now();

        const std::int64_t elapsed = nanosecondsBetween(start, stop);
        state.SetIterationTime(static_cast<double>(elapsed) / 1e9);
        totalTime += elapsed;
        taken += snapshots.size();
        for (const OrderBookSnapshot& snapshot : snapshots) {
            checkSnapshot(snapshot, depth);
        }
    }
    reportCommon(state, shape, taken);
    state.counters["batch_size"] = static_cast<double>(snapshotsPerIteration(depth));
    state.counters["ns_per_op"] = static_cast<double>(totalTime) / static_cast<double>(taken);
}

void measureLatency(benchmark::State& state, BookShape shape) {
    const std::size_t depth = shape.orders;
    InsertScenario scenario{shape};
    scenario.buildBook();
    const tradeflow::OrderBook& book = scenario.book();

    LatencySamples samples{static_cast<std::size_t>(state.max_iterations)};
    std::size_t taken = 0;
    for (auto _ : state) {
        const auto start = Clock::now();
        OrderBookSnapshot snapshot = book.getSnapshot();
        benchmark::DoNotOptimize(snapshot);
        benchmark::ClobberMemory();
        const auto stop = Clock::now();

        const std::int64_t elapsed = nanosecondsBetween(start, stop);
        state.SetIterationTime(static_cast<double>(elapsed) / 1e9);
        samples.add(elapsed);
        ++taken;
        checkSnapshot(snapshot, depth);
    }
    reportCommon(state, shape, taken);
    samples.report(state);
}

void registerThroughput(const std::string& name, BookShape shape) {
    benchmark::RegisterBenchmark(
        name, [shape](benchmark::State& state) { measureThroughput(state, shape); })
        ->UseManualTime();
}

}  // namespace

void registerSnapshotBenchmarks() {
    for (const std::size_t size : bookSizes) {
        registerThroughput("Snapshot/Throughput/" + std::to_string(size), standardShape(size));
    }
    for (const std::size_t size : bookSizes) {
        benchmark::RegisterBenchmark(
            "Snapshot/Latency/" + std::to_string(size),
            [size](benchmark::State& state) { measureLatency(state, standardShape(size)); })
            ->UseManualTime()
            ->Iterations(static_cast<benchmark::IterationCount>(snapshotSamples(size)))
            ->Repetitions(1);
    }
    for (const BookShape& shape : levelSweepShapes) {
        registerThroughput(
            "LevelSweep/Snapshot/levels:" + std::to_string(shape.levelsPerSide), shape);
    }
    for (const BookShape& shape : depthSweepShapes) {
        registerThroughput("DepthSweep/Snapshot/" + std::to_string(shape.orders), shape);
    }
}

}  // namespace bench
