#pragma once

#include <benchmark/benchmark.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The clock, and the statistics of individually timed operations.

namespace bench {

using Clock = std::chrono::steady_clock;

inline std::int64_t nanosecondsBetween(Clock::time_point start, Clock::time_point stop) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
}

struct ClockProperties {
    std::int64_t step;  // smallest change that the clock can show, in ns
    double overhead;    // average result of timing nothing, in ns
};
ClockProperties measureClock();

class LatencySamples {
public:
    // Reserves memory now, so that adding a sample never has to.
    explicit LatencySamples(std::size_t capacity) { samples_.reserve(capacity); }

    void add(std::int64_t nanoseconds) { samples_.push_back(nanoseconds); }

    // Adds samples, mean_ns, p50_ns, p95_ns, p99_ns, p999_ns and max_ns to the
    // output, each name starting with `prefix`. A percentile is left out when fewer
    // than 10 samples lie beyond it. Sorts the samples.
    void report(benchmark::State& state, const std::string& prefix = "");

private:
    std::vector<std::int64_t> samples_;
};

}  // namespace bench
