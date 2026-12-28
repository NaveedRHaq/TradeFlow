#include "benchmarks.hpp"
#include "book_layout.hpp"
#include "measure.hpp"
#include "scenarios.hpp"

#include <benchmark/benchmark.h>

#include <cstddef>
#include <string>

// Registers insertion, cancellation, matching and the mix.

namespace bench {

namespace {

constexpr std::size_t latencySamples = 1'000'000;

template <typename ScenarioType>
void registerThroughput(const std::string& name, BookShape shape) {
    benchmark::RegisterBenchmark(name,
                                 [shape](benchmark::State& state) {
                                     ScenarioType scenario{shape};
                                     measureThroughput(state, scenario);
                                 })
        ->UseManualTime();
}

template <typename ScenarioType>
void registerLatency(const std::string& name, BookShape shape, Detail detail) {
    // A fixed number of iterations gives a fixed number of samples.
    const std::size_t batches = latencySamples / ScenarioType{shape}.batchSize();
    benchmark::RegisterBenchmark(name,
                                 [shape, detail](benchmark::State& state) {
                                     ScenarioType scenario{shape};
                                     measureLatency(state, scenario, detail);
                                 })
        ->UseManualTime()
        ->Iterations(static_cast<benchmark::IterationCount>(batches))
        ->Repetitions(1);
}

// Throughput and latency for the five book sizes.
template <typename ScenarioType>
void registerScenario(const std::string& name, IdOrder ids = IdOrder::Sequential,
                      Detail detail = Detail::AllOperations) {
    for (const std::size_t size : bookSizes) {
        registerThroughput<ScenarioType>(name + "/Throughput/" + std::to_string(size),
                                         standardShape(size, ids));
    }
    for (const std::size_t size : bookSizes) {
        registerLatency<ScenarioType>(name + "/Latency/" + std::to_string(size),
                                      standardShape(size, ids), detail);
    }
}

// Only the number of levels changes.
template <typename ScenarioType>
void registerLevelSweep(const std::string& name) {
    for (const BookShape& shape : levelSweepShapes) {
        registerThroughput<ScenarioType>(
            "LevelSweep/" + name + "/levels:" + std::to_string(shape.levelsPerSide), shape);
    }
}

// Only the number of orders changes.
template <typename ScenarioType>
void registerDepthSweep(const std::string& name) {
    for (const BookShape& shape : depthSweepShapes) {
        registerThroughput<ScenarioType>(
            "DepthSweep/" + name + "/" + std::to_string(shape.orders), shape);
    }
}

}  // namespace

void registerOrderBenchmarks() {
    registerScenario<InsertScenario>("Insertion");
    registerScenario<CancelScenario>("Cancellation");
    registerScenario<SingleFillScenario>("MatchSingleFill");
    registerScenario<SweepScenario>("MatchSweep");
    registerScenario<PartialRestingFillScenario>("MatchPartialResting");
    registerScenario<PartialIncomingFillScenario>("MatchPartialIncoming");
    registerScenario<MixedScenario>("Mixed", IdOrder::Sequential, Detail::PerAction);

    registerScenario<InsertScenario>("InsertionRandomIds", IdOrder::Random);
    registerScenario<CancelScenario>("CancellationRandomIds", IdOrder::Random);
    registerScenario<MixedScenario>("MixedRandomIds", IdOrder::Random, Detail::PerAction);

    registerLevelSweep<InsertScenario>("Insertion");
    registerLevelSweep<CancelScenario>("Cancellation");
    registerLevelSweep<SingleFillScenario>("MatchSingleFill");

    registerDepthSweep<InsertScenario>("Insertion");
    registerDepthSweep<CancelScenario>("Cancellation");
    registerDepthSweep<MixedScenario>("Mixed");
}

}  // namespace bench
