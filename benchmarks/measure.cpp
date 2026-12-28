#include "measure.hpp"

#include "latency.hpp"
#include "operations.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace bench {

using tradeflow::OrderBook;
using tradeflow::Trade;

namespace {

// The history of a book cannot be cleared, so the whole book is replaced when it
// has recorded this many trades (24 MB).
constexpr std::size_t maxTradesPerBook = 1'000'000;

// What happened to the book during a benchmark. Updated outside the timed code.
class BookStatistics {
public:
    explicit BookStatistics(const Scenario& scenario)
        : levels_{scenario.levels()},
          target_{scenario.depth()},
          smallest_{target_},
          largest_{target_} {}

    void recordRebuild() { ++rebuilds_; }

    // Checks every result, and follows the depth from operation to operation.
    void recordBatch(const OrderBook& book, const std::vector<Operation>& operations,
                     const std::vector<OperationResult>& results) {
        auto depth = static_cast<std::ptrdiff_t>(target_);
        for (std::size_t i = 0; i < operations.size(); ++i) {
            checkResult(operations[i], results[i]);
            fills_ += results[i].trades.size();
            depth += operations[i].depthChange;
            smallest_ = std::min(smallest_, static_cast<std::size_t>(depth));
            largest_ = std::max(largest_, static_cast<std::size_t>(depth));
        }
        operations_ += operations.size();
        require(book.getOrderCount() == static_cast<std::size_t>(depth),
                "the book does not have the expected depth");

        const auto& trades = book.getTradeHistory().getTrades();
        historyTrades_ = std::max(historyTrades_, trades.size());
        historyBytes_ = std::max(historyBytes_, trades.capacity() * sizeof(Trade));
    }

    void report(benchmark::State& state, std::size_t batchSize) const {
        const auto count = [&state](const char* name, std::size_t value) {
            state.counters[name] = static_cast<double>(value);
        };
        state.SetItemsProcessed(static_cast<std::int64_t>(operations_));
        if (fills_ > 0) {
            state.counters["fills_per_second"] =
                benchmark::Counter(static_cast<double>(fills_), benchmark::Counter::kIsRate);
        }
        count("batch_size", batchSize);
        count("levels_per_side", levels_);
        count("depth_target", target_);
        count("depth_min", smallest_);
        count("depth_max", largest_);
        count("book_rebuilds", rebuilds_);
        count("history_trades_max", historyTrades_);
        count("history_bytes_max", historyBytes_);
    }

    std::size_t operations() const { return operations_; }

private:
    std::size_t levels_;
    std::size_t target_;
    std::size_t smallest_;
    std::size_t largest_;
    std::size_t operations_{0};
    std::size_t fills_{0};
    std::size_t rebuilds_{0};
    std::size_t historyTrades_{0};
    std::size_t historyBytes_{0};
};

void setIterationTime(benchmark::State& state, std::int64_t nanoseconds) {
    state.SetIterationTime(static_cast<double>(nanoseconds) / 1e9);
}

// Runs one batch per iteration. `runBatch` executes the operations and returns how
// long they took in nanoseconds; only that time counts.
template <typename RunBatch>
BookStatistics runBatches(benchmark::State& state, Scenario& scenario, RunBatch runBatch) {
    BookStatistics statistics{scenario};
    scenario.buildBook();

    for (auto _ : state) {
        if (scenario.book().getTradeHistory().getTradeCount() >= maxTradesPerBook) {
            scenario.buildBook();
            statistics.recordRebuild();
        }
        const std::vector<Operation> operations = scenario.nextBatch();
        std::vector<OperationResult> results(operations.size());

        setIterationTime(state, runBatch(operations, results));

        statistics.recordBatch(scenario.book(), operations, results);
        scenario.restoreBook(operations, results);
        require(scenario.book().getOrderCount() == scenario.depth(),
                "the book was not restored to its target depth");
    }
    return statistics;
}

}  // namespace

void measureThroughput(benchmark::State& state, Scenario& scenario) {
    std::int64_t totalTime = 0;
    const auto runBatch = [&](const std::vector<Operation>& operations,
                              std::vector<OperationResult>& results) {
        OrderBook& book = scenario.book();
        const auto start = Clock::now();
        for (std::size_t i = 0; i < operations.size(); ++i) {
            execute(book, operations[i], results[i]);
        }
        benchmark::DoNotOptimize(results.data());
        benchmark::ClobberMemory();
        const auto stop = Clock::now();

        const std::int64_t elapsed = nanosecondsBetween(start, stop);
        totalTime += elapsed;
        return elapsed;
    };

    const BookStatistics statistics = runBatches(state, scenario, runBatch);
    statistics.report(state, scenario.batchSize());
    state.counters["ns_per_op"] =
        static_cast<double>(totalTime) / static_cast<double>(statistics.operations());
}

void measureLatency(benchmark::State& state, Scenario& scenario, Detail detail) {
    const std::size_t capacity =
        static_cast<std::size_t>(state.max_iterations) * scenario.batchSize();
    const std::size_t actionCapacity = detail == Detail::PerAction ? capacity : 0;
    LatencySamples all{capacity};
    LatencySamples inserts{actionCapacity};
    LatencySamples cancels{actionCapacity};
    LatencySamples matches{actionCapacity};

    const auto addForAction = [&](Action action, std::int64_t elapsed) {
        switch (action) {
            case Action::Insert: inserts.add(elapsed); break;
            case Action::Cancel: cancels.add(elapsed); break;
            case Action::Match:  matches.add(elapsed); break;
        }
    };

    const auto runBatch = [&](const std::vector<Operation>& operations,
                              std::vector<OperationResult>& results) {
        OrderBook& book = scenario.book();
        std::int64_t batchTime = 0;
        for (std::size_t i = 0; i < operations.size(); ++i) {
            const auto start = Clock::now();
            execute(book, operations[i], results[i]);
            benchmark::DoNotOptimize(results.data());
            benchmark::ClobberMemory();
            const auto stop = Clock::now();

            const std::int64_t elapsed = nanosecondsBetween(start, stop);
            batchTime += elapsed;
            all.add(elapsed);
            if (detail == Detail::PerAction) {
                addForAction(operations[i].action, elapsed);
            }
        }
        return batchTime;
    };

    const BookStatistics statistics = runBatches(state, scenario, runBatch);
    statistics.report(state, scenario.batchSize());
    all.report(state);
    if (detail == Detail::PerAction) {
        inserts.report(state, "insert_");
        cancels.report(state, "cancel_");
        matches.report(state, "match_");
    }
}

}  // namespace bench
