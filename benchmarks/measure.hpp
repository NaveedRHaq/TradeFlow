#pragma once

#include "scenarios.hpp"

#include <benchmark/benchmark.h>

// Runs a scenario batch by batch, times it, and reports the results.

namespace bench {

// Two clock readings around each batch.
void measureThroughput(benchmark::State& state, Scenario& scenario);

enum class Detail { AllOperations, PerAction };

// Two clock readings around every single operation. PerAction also reports inserts,
// cancels and matches separately.
void measureLatency(benchmark::State& state, Scenario& scenario, Detail detail);

}  // namespace bench
