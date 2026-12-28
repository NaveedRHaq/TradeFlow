#include "latency.hpp"

#include <algorithm>
#include <limits>
#include <numeric>

namespace bench {

namespace {

struct Percentile {
    const char* name;
    std::size_t perThousand;
};

constexpr Percentile percentiles[]{
    {"p50_ns", 500}, {"p95_ns", 950}, {"p99_ns", 990}, {"p999_ns", 999}};

constexpr std::size_t samplesNeededBeyond = 10;

}  // namespace

ClockProperties measureClock() {
    constexpr int readings = 1'000'000;
    std::int64_t step = std::numeric_limits<std::int64_t>::max();
    std::int64_t total = 0;
    for (int i = 0; i < readings; ++i) {
        const auto start = Clock::now();
        const auto stop = Clock::now();
        const std::int64_t elapsed = nanosecondsBetween(start, stop);
        total += elapsed;
        if (elapsed > 0) {
            step = std::min(step, elapsed);
        }
    }
    return {step, static_cast<double>(total) / readings};
}

void LatencySamples::report(benchmark::State& state, const std::string& prefix) {
    const std::size_t count = samples_.size();
    state.counters[prefix + "samples"] = static_cast<double>(count);
    if (count == 0) {
        return;
    }

    std::sort(samples_.begin(), samples_.end());
    const auto total = std::accumulate(samples_.begin(), samples_.end(), std::int64_t{0});
    state.counters[prefix + "mean_ns"] =
        static_cast<double>(total) / static_cast<double>(count);
    state.counters[prefix + "max_ns"] = static_cast<double>(samples_.back());

    for (const auto& [name, perThousand] : percentiles) {
        // Nearest rank: the smallest sample that is >= this share of all samples.
        const std::size_t rank = (count * perThousand + 999) / 1'000;
        if (count - rank >= samplesNeededBeyond) {
            state.counters[prefix + name] = static_cast<double>(samples_[rank - 1]);
        }
    }
}

}  // namespace bench
