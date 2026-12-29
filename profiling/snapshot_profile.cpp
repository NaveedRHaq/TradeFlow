// Takes snapshots of books with the same orders, added in different sequences. The
// books are equal; only the places of the orders in memory differ.

#include "allocation_log.hpp"
#include "measure.hpp"
#include "mirror_book.hpp"
#include "order_flow.hpp"

#include <array>
#include <cstdio>
#include <functional>

using namespace profiling;
using namespace tradeflow;

namespace {

struct Place {
    Side side;
    std::size_t level;
};

// Decides the level of every new order. The n-th order of a level is always the same.
std::vector<Place> insertionSequence(const std::string& pattern, std::size_t orders,
                                     std::size_t levels) {
    const std::size_t perLevel = orders / (2 * levels);
    std::vector<Place> sequence;
    sequence.reserve(orders);
    if (pattern == "level-by-level") {
        for (const Side side : {Side::Buy, Side::Sell}) {
            for (std::size_t level = 0; level < levels; ++level) {
                sequence.insert(sequence.end(), perLevel, {side, level});
            }
        }
        return sequence;
    }
    for (std::size_t i = 0; i < perLevel; ++i) {
        for (std::size_t level = 0; level < levels; ++level) {
            sequence.push_back({Side::Buy, level});
            sequence.push_back({Side::Sell, level});
        }
    }
    if (pattern == "random") {
        Random random{seed};
        shuffle(random, sequence);
    } else if (pattern != "round-robin") {
        fail("the pattern is random, level-by-level or round-robin");
    }
    return sequence;
}

template <typename Book>
void fill(Book& book, const std::vector<Place>& sequence, std::size_t levels) {
    std::vector<std::size_t> added(2 * levels, 0);
    for (const auto& [side, level] : sequence) {
        const std::size_t queue = 2 * level + (side == Side::Buy ? 0 : 1);
        const OrderId id = 1 + added[queue]++ * 2 * levels + queue;
        book.add(limitOrder(id, side, levelPrice(side, level), static_cast<Quantity>(1 + id % 100)));
    }
}

// Equal for two snapshots with the same orders in the same sequence.
std::uint64_t checksum(const OrderBookSnapshot& snapshot) {
    std::uint64_t sum = 0;
    for (const auto* orders : {&snapshot.bids, &snapshot.asks}) {
        for (const Order& order : *orders) sum = sum * 31 + order.getOrderId();
    }
    return sum;
}

double medianTime(std::size_t repetitions, const std::function<double()>& timedOnce) {
    timedOnce();  // warm up
    std::vector<double> times;
    for (std::size_t i = 0; i < repetitions; ++i) times.push_back(timedOnce());
    return median(times);
}

using Queues = std::vector<const OrderQueue*>;

Queues queuesOf(const MirrorBook& book) {
    Queues queues;
    for (const auto& [price, level] : book.bids) queues.push_back(&level.orders);
    for (const auto& [price, level] : book.asks) queues.push_back(&level.orders);
    return queues;
}

// Only follows the pointers from order to order.
//
// oneByOne: the place of the next list is calculated from the end of the current one.
// The calculation adds zero, but the CPU does not know that, so it cannot start on the
// next list early.
template <bool oneByOne>
__attribute__((noinline)) void walk(const Queues& queues) {
    std::uintptr_t zero = 0;
    for (std::size_t i = 0; i < queues.size(); ++i) {
        const OrderQueue& queue = *queues[oneByOne ? i + zero : i];
        const Order* last = nullptr;
        for (const Order& order : queue) last = &order;
        asm volatile("eor %0, %1, %1" : "=r"(zero) : "r"(last));
    }
}

// The copy without waiting for scattered orders: the source is one block.
struct Block {
    std::vector<Order> orders;
    std::vector<std::size_t> counts;
    std::size_t bids{0};
};

template <bool reserve>
double timeCopyFromBlock(const Block& block) {
    const auto start = Clock::now();
    std::array<std::vector<Order>, 2> sides;
    if constexpr (reserve) {
        sides[0].reserve(block.bids);
        sides[1].reserve(block.orders.size() - block.bids);
    }
    auto from = block.orders.begin();
    for (std::size_t i = 0; i < block.counts.size(); ++i) {
        std::vector<Order>& side = sides[i < block.counts.size() / 2 ? 0 : 1];
        const auto to = from + static_cast<std::ptrdiff_t>(block.counts[i]);
        side.insert(side.end(), from, to);
        from = to;
    }
    keep(sides);
    return nanosecondsSince(start);
}

}  // namespace

int main(int argc, char** argv) {
    const char* usage =
        "snapshot_profile <orders> <levels per side> <random|level-by-level|round-robin> [seconds]";
    const std::size_t orders = numberArgument(argc, argv, 1, usage);
    const std::size_t levels = numberArgument(argc, argv, 2, usage);
    if (argc < 4) fail(usage);
    const std::string pattern = argv[3];
    require(orders % (2 * levels) == 0, "every level needs the same number of orders");
    preferPerformanceCores();

    const std::vector<Place> sequence = insertionSequence(pattern, orders, levels);
    EngineBook engine;
    fill(engine, sequence, levels);
    const auto timeEngine = [&] {
        const auto start = Clock::now();
        const OrderBookSnapshot snapshot = engine.book.getSnapshot();
        keep(snapshot);
        return nanosecondsSince(start);
    };

    if (argc > 4) {  // only the real engine, to be watched by a profiler
        const auto seconds = static_cast<double>(numberArgument(argc, argv, 4, usage));
        std::fprintf(stderr, "ready\n");
        const auto start = Clock::now();
        while (nanosecondsSince(start) < seconds * 1e9) {
            const ProfiledRegion region;
            timeEngine();
        }
        return 0;
    }

    MirrorBook mirror;
    fill(mirror, sequence, levels);
    const Queues queues = queuesOf(mirror);
    const OrderBookSnapshot snapshot = engine.book.getSnapshot();
    require(checksum(snapshot) == checksum(mirror.snapshot()), "the two books differ");

    Block block;
    block.orders = snapshot.bids;
    block.bids = snapshot.bids.size();
    block.orders.insert(block.orders.end(), snapshot.asks.begin(), snapshot.asks.end());
    for (const OrderQueue* queue : queues) block.counts.push_back(queue->size());

    const std::size_t repetitions = 20'000'000 / orders;
    const double engineTime = medianTime(repetitions, timeEngine);
    const double mirrorTime = medianTime(repetitions, [&] {
        const auto start = Clock::now();
        const OrderBookSnapshot copy = mirror.snapshot();
        keep(copy);
        return nanosecondsSince(start);
    });
    const auto timeWalk = [&](auto walkFunction) {
        return medianTime(repetitions, [&] {
            const auto start = Clock::now();
            walkFunction(queues);
            return nanosecondsSince(start);
        });
    };
    const double walkTime = timeWalk(walk<false>);
    const double oneByOneTime = timeWalk(walk<true>);
    const double blockGrowing = medianTime(repetitions, [&] { return timeCopyFromBlock<false>(block); });
    const double blockReserved = medianTime(repetitions, [&] { return timeCopyFromBlock<true>(block); });

    allocationLogEnabled = true;
    const std::uint64_t faultsBefore = pageFaults();
    timeEngine();
    const std::uint64_t faults = pageFaults() - faultsBefore;
    allocationLogEnabled = false;

    std::printf("{\"experiment\": \"snapshot\", \"orders\": %zu, \"levels\": %zu, "
                "\"pattern\": \"%s\", \"checksum\": \"%llx\", \"engine_us\": %.1f, "
                "\"mirror_us\": %.1f, \"walk_us\": %.1f, \"walk_one_by_one_us\": %.1f, "
                "\"block_growing_us\": %.1f, \"block_reserved_us\": %.1f, \"allocations\": %llu, "
                "\"allocated_mb\": %.2f, \"page_faults\": %llu}\n",
                orders, levels, pattern.c_str(), checksum(snapshot), engineTime / 1e3,
                mirrorTime / 1e3, walkTime / 1e3, oneByOneTime / 1e3, blockGrowing / 1e3,
                blockReserved / 1e3, allocationLog.allocations,
                static_cast<double>(allocationLog.requestedBytes) / 1e6, faults);
}
