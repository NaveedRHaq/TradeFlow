// Finds out which step of a cancel takes the time.
//
// Every row does the same as the row before it plus one more step, so the difference
// between two rows is what the extra step adds. The CPU works on several steps at
// once, so this is not the time that the step would take alone.

#include "measure.hpp"
#include "mirror_book.hpp"
#include "order_flow.hpp"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <utility>

using namespace profiling;
using namespace tradeflow;

namespace {

enum class Step {
    LoopOnly,       // only read the ids
    Find,           // look the id up in the hash table
    ReadOrder,      // follow the iterator and read side and price
    UnlinkIndex,    // take the node out of the hash table, but keep its memory
    FreeIndex,      // also free the memory of that node
    UnlinkOrder,    // take the order out of its list, but keep its memory
    FreeOrder       // also free the memory of the order: now the cancel is complete
};
constexpr std::array<const char*, 7> stepNames{
    "loop only", "find", "read order", "unlink index", "free index node",
    "unlink order", "free order node"};

// What a row left undone. It is completed outside the measured time.
struct Unfinished {
    struct Removal {
        OrderEntry entry;
        Side side;
        Price price;
    };
    std::vector<Removal> removals;
    std::vector<OrderIndex::node_type> indexNodes;
    OrderQueue orderNodes;
};

std::size_t erasedLevels = 0;

template <Step last>
__attribute__((noinline)) void cancelUpTo(MirrorBook& book, const std::vector<OrderId>& ids,
                                          Unfinished& unfinished) {
    for (const OrderId id : ids) {
        if constexpr (last == Step::LoopOnly) {
            keep(id);
            continue;
        }
        const auto it = book.orders.find(id);
        if (it == book.orders.end()) fail("an order was not found");
        if constexpr (last == Step::Find) {
            keep(&*it);
            continue;
        }
        const OrderEntry entry = it->second;
        const Side side = entry.location->getSide();
        const Price price = entry.location->getPrice().value();
        if constexpr (last == Step::ReadOrder) {
            keep(side);
            keep(price);
            continue;
        }
        if constexpr (last == Step::UnlinkIndex) {
            unfinished.indexNodes.push_back(book.orders.extract(it));
        } else {
            book.orders.erase(it);
        }
        if constexpr (last == Step::UnlinkIndex || last == Step::FreeIndex) {
            unfinished.removals.push_back({entry, side, price});
            continue;
        }
        if constexpr (last == Step::UnlinkOrder) {
            entry.level->totalQuantity -= entry.location->getRemainingQuantity();
            unfinished.orderNodes.splice(unfinished.orderNodes.end(), entry.level->orders,
                                         entry.location);
        } else {
            entry.level->removeOrder(entry.location);
        }
        if (entry.level->empty()) {
            book.eraseLevel(side, price);
            ++erasedLevels;
        }
    }
}

void finish(MirrorBook& book, const std::vector<OrderId>& ids, Unfinished& unfinished) {
    for (const auto& [entry, side, price] : unfinished.removals) {
        entry.level->removeOrder(entry.location);
        if (entry.level->empty()) book.eraseLevel(side, price);
    }
    unfinished.removals.clear();
    unfinished.indexNodes.clear();
    unfinished.orderNodes.clear();
    for (const OrderId id : ids) book.cancel(id);  // does nothing if it is already gone
}

using StepFunction = void (*)(MirrorBook&, const std::vector<OrderId>&, Unfinished&);
constexpr std::array<StepFunction, 7> stepFunctions{
    cancelUpTo<Step::LoopOnly>,    cancelUpTo<Step::Find>,
    cancelUpTo<Step::ReadOrder>,   cancelUpTo<Step::UnlinkIndex>,
    cancelUpTo<Step::FreeIndex>,   cancelUpTo<Step::UnlinkOrder>,
    cancelUpTo<Step::FreeOrder>};

// Complete cancels only, as in cancel_profile. If this differs from the real engine,
// the rows below say little about it.
void measureMirror(CancelFlow<MirrorBook>& flow, std::size_t orders, std::size_t levels) {
    constexpr std::size_t batchSize = 1'000;
    Unfinished unfinished;
    double nanoseconds = 0;
    std::size_t cancels = 0;
    while (nanoseconds < 0.5e9) {
        const std::vector<Order> chosen = flow.choose(batchSize);
        const std::vector<OrderId> ids = idsOf(chosen);
        const auto start = Clock::now();
        cancelUpTo<Step::FreeOrder>(flow.book(), ids, unfinished);
        nanoseconds += nanosecondsSince(start);
        cancels += batchSize;
        flow.refill(chosen);
    }
    erasedLevels = 0;
    std::printf("{\"experiment\": \"mirror check\", \"orders\": %zu, \"levels\": %zu, "
                "\"ns\": %.1f}\n",
                orders, levels, nanoseconds / static_cast<double>(cancels));
}

void measureSteps(CancelFlow<MirrorBook>& flow, std::size_t orders, std::size_t levels) {
    constexpr std::size_t batchSize = 1'000;
    constexpr std::size_t rounds = 200;

    Unfinished unfinished;
    unfinished.removals.reserve(batchSize);
    unfinished.indexNodes.reserve(batchSize);

    std::array<std::vector<double>, stepNames.size()> times;
    for (std::size_t round = 0; round < rounds; ++round) {
        for (std::size_t step = 0; step < stepNames.size(); ++step) {
            const std::vector<Order> chosen = flow.choose(batchSize);
            const std::vector<OrderId> ids = idsOf(chosen);
            const auto start = Clock::now();
            stepFunctions[step](flow.book(), ids, unfinished);
            times[step].push_back(nanosecondsSince(start) / batchSize);
            finish(flow.book(), ids, unfinished);
            flow.refill(chosen);
        }
    }
    for (std::size_t step = 0; step < stepNames.size(); ++step) {
        std::printf("{\"experiment\": \"cancel steps\", \"orders\": %zu, \"levels\": %zu, "
                    "\"up_to\": \"%s\", \"ns\": %.1f}\n",
                    orders, levels, stepNames[step], median(times[step]));
    }
    // Two of the rows erase levels.
    std::printf("{\"experiment\": \"erased levels\", \"orders\": %zu, \"levels\": %zu, "
                "\"per_1000_cancels\": %.2f}\n",
                orders, levels, static_cast<double>(erasedLevels) / (2.0 * rounds));
}

// --------------------------------------------------
// Why freeing memory is slow
// --------------------------------------------------

// Every row cancels completely, but puts the memory of the two nodes aside. In the
// place of the two frees it does something else.
enum class InsteadOfFree {
    Nothing, Atomic, Barrier, Instructions50, Instructions100, Instructions250, OtherBlock, RealFree
};
constexpr std::array<const char*, 8> insteadNames{
    "nothing", "atomic addition", "memory barrier", "50 simple instructions",
    "100 simple instructions", "250 simple instructions", "allocate and free another block",
    "the real free"};

std::atomic<std::uint64_t> atomicNumber{0};

// They use no memory and do not wait for each other. All they do is take up room in the
// list of instructions that the CPU can work on at once.
#define SIMPLE_INSTRUCTIONS(count) \
    asm volatile(".rept " #count "\n eor x9, x10, #1\n .endr" : : : "x9")

template <InsteadOfFree instead>
void replaceFree() {
    if constexpr (instead == InsteadOfFree::Atomic) {
        atomicNumber.fetch_add(1, std::memory_order_acq_rel);
    } else if constexpr (instead == InsteadOfFree::Barrier) {
        std::atomic_thread_fence(std::memory_order_seq_cst);
    } else if constexpr (instead == InsteadOfFree::Instructions50) {
        SIMPLE_INSTRUCTIONS(50);
    } else if constexpr (instead == InsteadOfFree::Instructions100) {
        SIMPLE_INSTRUCTIONS(100);
    } else if constexpr (instead == InsteadOfFree::Instructions250) {
        SIMPLE_INSTRUCTIONS(250);
    } else if constexpr (instead == InsteadOfFree::OtherBlock) {
        void* block = std::malloc(64);
        keep(block);
        std::free(block);
    }
}

template <InsteadOfFree instead>
__attribute__((noinline)) void cancelWithoutFree(MirrorBook& book, const std::vector<OrderId>& ids,
                                                 Unfinished& unfinished) {
    for (const OrderId id : ids) {
        const auto it = book.orders.find(id);
        if (it == book.orders.end()) fail("an order was not found");
        const OrderEntry entry = it->second;
        const Side side = entry.location->getSide();
        const Price price = entry.location->getPrice().value();
        unfinished.indexNodes.push_back(book.orders.extract(it));
        replaceFree<instead>();
        entry.level->totalQuantity -= entry.location->getRemainingQuantity();
        unfinished.orderNodes.splice(unfinished.orderNodes.end(), entry.level->orders,
                                     entry.location);
        replaceFree<instead>();
        if (entry.level->empty()) book.eraseLevel(side, price);
    }
}

constexpr std::array<StepFunction, 8> insteadFunctions{
    cancelWithoutFree<InsteadOfFree::Nothing>, cancelWithoutFree<InsteadOfFree::Atomic>,
    cancelWithoutFree<InsteadOfFree::Barrier>, cancelWithoutFree<InsteadOfFree::Instructions50>,
    cancelWithoutFree<InsteadOfFree::Instructions100>,
    cancelWithoutFree<InsteadOfFree::Instructions250>,
    cancelWithoutFree<InsteadOfFree::OtherBlock>, cancelUpTo<Step::FreeOrder>};

void measureFree(CancelFlow<MirrorBook>& flow, std::size_t orders, std::size_t levels) {
    constexpr std::size_t batchSize = 1'000;
    constexpr std::size_t rounds = 200;

    Unfinished unfinished;
    unfinished.indexNodes.reserve(batchSize);
    std::array<std::vector<double>, insteadNames.size()> times;
    std::array<std::vector<double>, insteadNames.size()> instructions;
    const CpuUsage overhead = cpuUsageOverhead();
    for (std::size_t round = 0; round < rounds; ++round) {
        for (std::size_t i = 0; i < insteadNames.size(); ++i) {
            const std::vector<Order> chosen = flow.choose(batchSize);
            const std::vector<OrderId> ids = idsOf(chosen);
            const CpuUsage before = cpuUsage();
            const auto start = Clock::now();
            insteadFunctions[i](flow.book(), ids, unfinished);
            times[i].push_back(nanosecondsSince(start) / batchSize);
            instructions[i].push_back(static_cast<double>(cpuUsage().instructions -
                                                          before.instructions - overhead.instructions) /
                                      batchSize);
            finish(flow.book(), ids, unfinished);
            flow.refill(chosen);
        }
    }
    for (std::size_t i = 0; i < insteadNames.size(); ++i) {
        std::printf("{\"experiment\": \"cancel without free\", \"orders\": %zu, \"levels\": %zu, "
                    "\"instead\": \"%s\", \"ns\": %.1f, \"instructions\": %.0f}\n",
                    orders, levels, insteadNames[i], median(times[i]), median(instructions[i]));
    }
}

// --------------------------------------------------
// The same cancels with the data in different places
// --------------------------------------------------

enum class Prepare { Nothing, Pages, Lines };
constexpr std::array<const char*, 3> prepareNames{"nothing", "address translations", "data"};

using Address = const volatile char*;

template <typename T>
Address addressOf(const T& object) {
    return reinterpret_cast<Address>(&object);
}

// Five of the places that a cancel uses. The hash bucket and the node before the
// order's own node in the hash table cannot be reached through public functions.
std::vector<Address> placesOf(const MirrorBook& book, OrderId id) {
    const auto it = book.orders.find(id);
    const auto [level, location] = it->second;
    std::vector<Address> places{addressOf(*it), addressOf(*location)};
    if (std::next(it) != book.orders.end()) places.push_back(addressOf(*std::next(it)));
    if (location != level->orders.begin()) places.push_back(addressOf(*std::prev(location)));
    if (std::next(location) != level->orders.end()) {
        places.push_back(addressOf(*std::next(location)));
    }
    return places;
}

// Fills the caches with other data.
void emptyCaches() {
    static std::vector<std::uint64_t> other(std::size_t{128} * 1024 * 1024 / 8);
    for (std::size_t i = 0; i < other.size(); i += 8) ++other[i];
    keep(other.data());
}

// Reads another cache line of the same 16 KB page: the address translation gets ready,
// the data does not. That line lies outside the object on purpose, which
// AddressSanitizer would report. The page itself is in use, so the read is safe.
__attribute__((no_sanitize("address"))) void readSamePage(Address place) {
    const auto number = reinterpret_cast<std::uintptr_t>(place) ^ 8'192;
    const char value = *reinterpret_cast<Address>(number);
    keep(value);
}

void measurePlaces(CancelFlow<MirrorBook>& flow, std::size_t orders, std::size_t levels) {
    constexpr std::size_t batchSize = 100;  // few enough for all places to fit in the caches
    constexpr std::size_t rounds = 100;

    Unfinished unfinished;
    std::array<std::vector<double>, prepareNames.size()> times;
    for (std::size_t round = 0; round < rounds; ++round) {
        for (std::size_t prepare = 0; prepare < prepareNames.size(); ++prepare) {
            const std::vector<Order> chosen = flow.choose(batchSize);
            const std::vector<OrderId> ids = idsOf(chosen);
            std::vector<Address> places;
            for (const OrderId id : ids) {
                for (const Address place : placesOf(flow.book(), id)) places.push_back(place);
            }
            emptyCaches();

            if (static_cast<Prepare>(prepare) == Prepare::Pages) {
                for (const Address place : places) readSamePage(place);
            } else if (static_cast<Prepare>(prepare) == Prepare::Lines) {
                for (const Address place : places) keep(*place);
                for (const OrderId id : ids) keep(flow.book().orders.contains(id));
            }

            const auto start = Clock::now();
            cancelUpTo<Step::FreeOrder>(flow.book(), ids, unfinished);
            times[prepare].push_back(nanosecondsSince(start) / batchSize);
            flow.refill(chosen);
        }
    }
    for (std::size_t prepare = 0; prepare < prepareNames.size(); ++prepare) {
        std::printf("{\"experiment\": \"cancel after emptying the caches\", \"orders\": %zu, "
                    "\"levels\": %zu, \"prepared\": \"%s\", \"ns\": %.1f}\n",
                    orders, levels, prepareNames[prepare], median(times[prepare]));
    }
}

}  // namespace

int main(int argc, char** argv) {
    const char* usage = "cancel_steps <orders> <levels per side>";
    const std::size_t orders = numberArgument(argc, argv, 1, usage);
    const std::size_t levels = numberArgument(argc, argv, 2, usage);
    preferPerformanceCores();

    CancelFlow<MirrorBook> flow{orders, levels};
    flow.age();
    measureMirror(flow, orders, levels);
    measureSteps(flow, orders, levels);
    measureFree(flow, orders, levels);
    measurePlaces(flow, orders, levels);
}
