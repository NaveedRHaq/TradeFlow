// Lets the trade history grow to 5 million trades and splits the slow orders into
// getting memory, using new pages, copying and freeing.

#include "allocation_log.hpp"
#include "measure.hpp"
#include "mirror_book.hpp"
#include "order_flow.hpp"

#include <cstdio>

using namespace profiling;
using namespace tradeflow;

namespace {

constexpr std::size_t tradesToRecord = 5'000'000;
constexpr std::size_t restingOrders = 1'000;
constexpr std::size_t levels = 25;
constexpr Quantity lot = 10;

// The page of its last byte, because a trade can lie on two pages.
std::uintptr_t pageOfLastTrade(const Trades& trades) {
    return (reinterpret_cast<std::uintptr_t>(trades.data() + trades.size()) - 1) / 16'384;
}

void growWithTheEngine(bool touchFirst) {
    EngineBook engine;
    OrderId nextId = 1;
    for (std::size_t i = 0; i < restingOrders; ++i) {
        const Side side = i % 2 == 0 ? Side::Buy : Side::Sell;
        engine.add(limitOrder(nextId++, side, levelPrice(side, i / 2 % levels), lot));
    }
    const Trades& history = engine.book.getTradeHistory().getTrades();
    const char* mode = touchFirst ? "pages used before" : "normal";

    touchLargeBlocks = touchFirst;
    allocationLogEnabled = true;
    std::vector<double> samePage;
    std::vector<double> newPage;
    samePage.reserve(tradesToRecord);
    newPage.reserve(tradesToRecord);
    std::uintptr_t page = 0;

    for (std::size_t i = 0; i < tradesToRecord; ++i) {
        const Side side = i % 2 == 0 ? Side::Buy : Side::Sell;
        const Order order = limitOrder(nextId++, side, side == Side::Buy ? 200'000 : 1, lot);
        const std::size_t capacity = history.capacity();
        const std::uint64_t faultsBefore =
            history.size() == capacity ? pageFaults() : 0;  // only when it will grow
        allocationLog = {};

        const auto start = Clock::now();
        const Trades trades = engine.book.addOrder(order);
        const double elapsed = nanosecondsSince(start);

        require(trades.size() == 1, "expected exactly one fill");
        if (history.capacity() != capacity) {
            const AllocationLog log = allocationLog;
            const std::size_t bytes = history.capacity() * sizeof(Trade);
            if (bytes >= AllocationLog::largeBytes) {
                std::printf("{\"experiment\": \"history growth\", \"mode\": \"%s\", "
                            "\"new_mb\": %.1f, \"copied_mb\": %.1f, \"total_us\": %.1f, "
                            "\"allocate_us\": %.1f, \"touch_us\": %.1f, \"free_us\": %.1f, "
                            "\"copy_us\": %.1f, \"page_faults\": %llu}\n",
                            mode, static_cast<double>(bytes) / 1e6,
                            static_cast<double>(capacity * sizeof(Trade)) / 1e6, elapsed / 1e3,
                            log.allocateNanoseconds / 1e3, log.touchNanoseconds / 1e3,
                            log.freeNanoseconds / 1e3,
                            (elapsed - log.allocateNanoseconds - log.touchNanoseconds -
                             log.freeNanoseconds) / 1e3,
                            pageFaults() - faultsBefore);
            }
        } else {
            (pageOfLastTrade(history) == page ? samePage : newPage).push_back(elapsed);
        }
        page = pageOfLastTrade(history);

        const Side restingSide = side == Side::Buy ? Side::Sell : Side::Buy;
        engine.add(limitOrder(nextId++, restingSide, trades[0].price, lot));
    }
    allocationLogEnabled = false;
    std::printf("{\"experiment\": \"history pages\", \"mode\": \"%s\", \"orders_same_page\": %zu, "
                "\"median_ns_same_page\": %.0f, \"orders_new_page\": %zu, "
                "\"median_ns_new_page\": %.0f}\n",
                mode, samePage.size(), median(samePage), newPage.size(), median(newPage));
}

__attribute__((noinline)) void recordTrades(TradeHistory& history, const Trades& one) {
    for (std::size_t i = 0; i < tradesToRecord; ++i) history.recordTrades(one);
}

// Only the history, again and again, to be watched by a profiler.
void growForProfiler(double seconds) {
    const Trades one{Trade{1, 2, 100'000, lot}};
    std::fprintf(stderr, "ready\n");
    const auto start = Clock::now();
    const ProfiledRegion region;
    while (nanosecondsSince(start) < seconds * 1e9) {
        TradeHistory history;
        recordTrades(history, one);
        keep(history.getTradeCount());
    }
}

}  // namespace

int main(int argc, char** argv) {
    const char* usage = "history_profile <normal|touched> | history_profile loop <seconds>";
    if (argc < 2) fail(usage);
    const std::string mode = argv[1];
    preferPerformanceCores();
    if (mode == "loop") {
        growForProfiler(static_cast<double>(numberArgument(argc, argv, 2, usage)));
    } else if (mode == "normal" || mode == "touched") {
        growWithTheEngine(mode == "touched");
    } else {
        fail(usage);
    }
}
