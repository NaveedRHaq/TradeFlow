#include "benchmarks.hpp"
#include "book_layout.hpp"
#include "latency.hpp"
#include "operations.hpp"
#include "scenarios.hpp"

#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Lets the trade history of one book grow without ever replacing the book.
//
// The history is a std::vector<Trade>. When it is full, the next trade makes it
// allocate a larger block and copy every old trade, so that one order is slow.

namespace bench {

namespace {

using tradeflow::OrderBook;
using tradeflow::Trade;

constexpr std::size_t tradesToRecord = 5'000'000;
constexpr std::size_t oneMegabyte = 1'000'000;

std::size_t historyCapacity(const OrderBook& book) {
    return book.getTradeHistory().getTrades().capacity();
}

// Latencies of the orders that made the history grow.
class Reallocations {
public:
    void add(std::size_t newCapacity, std::int64_t elapsed) {
        ++count_;
        slowest_ = std::max(slowest_, elapsed);
        const std::size_t bytes = newCapacity * sizeof(Trade);
        if (bytes >= oneMegabyte) {
            large_.push_back({bytes, elapsed});
        }
    }

    void report(benchmark::State& state) const {
        state.counters["realloc_count"] = static_cast<double>(count_);
        state.counters["realloc_max_ns"] = static_cast<double>(slowest_);
        for (const auto& [bytes, elapsed] : large_) {
            const std::string megabytes = std::to_string(bytes / oneMegabyte);
            state.counters["realloc_to_" + megabytes + "MB_ns"] = static_cast<double>(elapsed);
        }
    }

private:
    struct Large {
        std::size_t bytes;
        std::int64_t elapsed;
    };
    std::size_t count_{0};
    std::int64_t slowest_{0};
    std::vector<Large> large_;
};

void growHistory(benchmark::State& state, std::size_t depth) {
    SingleFillScenario scenario{standardShape(depth)};
    scenario.buildBook();
    OrderBook& book = scenario.book();

    LatencySamples normal{tradesToRecord};  // orders that did not make the history grow
    Reallocations reallocations;
    std::size_t capacity = historyCapacity(book);

    for (auto _ : state) {
        const std::vector<Operation> operations = scenario.nextBatch();
        std::vector<OperationResult> results(operations.size());
        std::int64_t batchTime = 0;

        for (std::size_t i = 0; i < operations.size(); ++i) {
            const auto start = Clock::now();
            execute(book, operations[i], results[i]);
            benchmark::DoNotOptimize(results.data());
            benchmark::ClobberMemory();
            const auto stop = Clock::now();

            const std::int64_t elapsed = nanosecondsBetween(start, stop);
            batchTime += elapsed;
            if (historyCapacity(book) == capacity) {
                normal.add(elapsed);
            } else {
                capacity = historyCapacity(book);
                reallocations.add(capacity, elapsed);
            }
        }

        state.SetIterationTime(static_cast<double>(batchTime) / 1e9);
        for (std::size_t i = 0; i < operations.size(); ++i) {
            checkResult(operations[i], results[i]);
        }
        scenario.restoreBook(operations, results);
        require(book.getOrderCount() == depth, "the book was not restored to its target depth");
    }

    const std::size_t trades = book.getTradeHistory().getTradeCount();
    require(trades == tradesToRecord, "the history does not contain every trade");

    state.SetItemsProcessed(static_cast<std::int64_t>(trades));
    state.counters["depth_target"] = static_cast<double>(depth);
    state.counters["depth_min"] = static_cast<double>(depth - scenario.batchSize());
    state.counters["depth_max"] = static_cast<double>(depth);
    state.counters["history_trades"] = static_cast<double>(trades);
    state.counters["history_bytes_used"] = static_cast<double>(trades * sizeof(Trade));
    state.counters["history_bytes_allocated"] = static_cast<double>(capacity * sizeof(Trade));
    normal.report(state);
    reallocations.report(state);
}

}  // namespace

void registerHistoryBenchmarks() {
    for (const std::size_t size : bookSizes) {
        const std::size_t batches = tradesToRecord / batchSizeFor(size);
        benchmark::RegisterBenchmark(
            "HistoryGrowth/" + std::to_string(size),
            [size](benchmark::State& state) { growHistory(state, size); })
            ->UseManualTime()
            ->Iterations(static_cast<benchmark::IterationCount>(batches))
            ->Repetitions(1);
    }
}

}  // namespace bench
