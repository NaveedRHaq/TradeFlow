// Cancels random orders in the real engine for some seconds, to be watched by a
// profiler. Also prints time, cycles and instructions per cancel.

#include "measure.hpp"
#include "mirror_book.hpp"
#include "order_flow.hpp"

#include <cstdio>

using namespace profiling;

namespace {

// Not inlined, so that profilers show it as a separate function: everything below it
// is cancelling, everything outside it is preparation.
__attribute__((noinline)) std::size_t profiledCancels(tradeflow::OrderBook& book,
                                                      const std::vector<tradeflow::OrderId>& ids) {
    std::size_t cancelled = 0;
    for (const tradeflow::OrderId id : ids) {
        cancelled += book.cancelOrder(id) ? 1 : 0;
    }
    return cancelled;
}

}  // namespace

int main(int argc, char** argv) {
    const char* usage = "cancel_profile <orders> <levels per side> <seconds> [cancels per batch]";
    const std::size_t orders = numberArgument(argc, argv, 1, usage);
    const std::size_t levels = numberArgument(argc, argv, 2, usage);
    const std::size_t seconds = numberArgument(argc, argv, 3, usage);
    // Hardware counters need larger batches, because they are not read often enough to
    // look inside a small one.
    const std::size_t batchSize = argc > 4 ? numberArgument(argc, argv, 4, usage) : 1'000;
    preferPerformanceCores();

    CancelFlow<EngineBook> flow{orders, levels};
    flow.age();
    std::fprintf(stderr, "ready\n");  // the scripts wait for this before they attach

    const CpuUsage overhead = cpuUsageOverhead();
    double nanoseconds = 0;
    double cycles = 0;
    double instructions = 0;
    std::size_t cancels = 0;

    const auto start = Clock::now();
    while (nanosecondsSince(start) < static_cast<double>(seconds) * 1e9) {
        const std::vector<tradeflow::Order> chosen = flow.choose(batchSize);
        const std::vector<tradeflow::OrderId> ids = idsOf(chosen);

        const CpuUsage before = cpuUsage();
        const auto batchStart = Clock::now();
        std::size_t cancelled = 0;
        {
            const ProfiledRegion region;
            cancelled = profiledCancels(flow.book().book, ids);
        }
        nanoseconds += nanosecondsSince(batchStart);
        const CpuUsage after = cpuUsage();

        require(cancelled == batchSize, "an order was not found");
        cycles += static_cast<double>(after.cycles - before.cycles - overhead.cycles);
        instructions +=
            static_cast<double>(after.instructions - before.instructions - overhead.instructions);
        cancels += cancelled;
        flow.refill(chosen);
    }

    const auto count = static_cast<double>(cancels);
    std::printf("{\"experiment\": \"cancel\", \"orders\": %zu, \"levels\": %zu, \"cancels\": %zu, "
                "\"ns\": %.1f, \"cycles\": %.1f, \"instructions\": %.1f}\n",
                orders, levels, cancels, nanoseconds / count, cycles / count,
                instructions / count);
}
