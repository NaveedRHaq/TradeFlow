// Shows how the data of a book lies in memory: sizes, padding, the hash table, bytes
// per order, and how far apart the things are that one cancel needs.
//
// Only one book per run: a second one would get memory that the first one gave back,
// and lie in memory differently.

#include "allocation_log.hpp"
#include "measure.hpp"
#include "mirror_book.hpp"
#include "order_flow.hpp"

#include <cstdio>
#include <iterator>
#include <set>

using namespace profiling;
using namespace tradeflow;

namespace {

template <typename T>
void printType(const char* name) {
    std::printf("  %-28s sizeof %4zu   alignof %2zu\n", name, sizeof(T), alignof(T));
}

template <typename T, typename... Members>
void printPadding(const char* name) {
    const std::size_t members = (sizeof(Members) + ...);
    std::printf("  %-28s members %4zu   padding %2zu\n", name, members, sizeof(T) - members);
}

void printTypes() {
    std::printf("Types (bytes)\n");
    printType<Order>("Order");
    printType<Trade>("Trade");
    printType<OrderEntry>("OrderEntry");
    printType<PriceLevel>("PriceLevel");
    printType<std::optional<Price>>("std::optional<Price>");
    printType<OrderQueue>("OrderQueue (std::list)");
    printType<OrderQueue::iterator>("OrderQueue::iterator");
    printType<OrderIndex>("OrderIndex (unordered_map)");
    printType<OrderIndex::value_type>("OrderIndex::value_type");
    printType<Bids>("Bids (std::map)");
    printType<Bids::value_type>("Bids::value_type");
    printType<Trades>("Trades (std::vector)");
    printType<OrderBook>("OrderBook");

    // The members of Order are private, so their types are repeated here. For the
    // exact position of each member, use profiling/record_layout.sh.
    std::printf("\nPadding inside a type (bytes)\n");
    printPadding<Order, OrderType, TimeInForce, OrderId, Side, std::optional<Price>, Quantity,
                 Quantity>("Order");
    printPadding<std::optional<Price>, Price, bool>("std::optional<Price>");
    printPadding<Trade, OrderId, OrderId, Price, Quantity>("Trade");
    printPadding<OrderEntry, PriceLevel*, OrderQueue::iterator>("OrderEntry");
    printPadding<PriceLevel, OrderQueue, std::uint64_t>("PriceLevel");
}

void printHashTable(const OrderIndex& index) {
    std::size_t used = 0;
    std::size_t longest = 0;
    double comparisons = 0;  // the k-th order of a bucket needs k comparisons
    for (std::size_t bucket = 0; bucket < index.bucket_count(); ++bucket) {
        const std::size_t size = index.bucket_size(bucket);
        used += size > 0 ? 1 : 0;
        longest = std::max(longest, size);
        comparisons += static_cast<double>(size * (size + 1)) / 2;
    }
    const auto orders = static_cast<double>(index.size());
    std::printf("  hash table: %zu buckets, load factor %.2f, %.0f%% of the buckets used, "
                "longest %zu, %.2f orders compared per lookup\n",
                index.bucket_count(), static_cast<double>(index.load_factor()),
                100 * static_cast<double>(used) / static_cast<double>(index.bucket_count()),
                longest, comparisons / orders);
}

void printMemory(std::size_t orders, std::size_t buckets) {
    const AllocationLog& log = allocationLog;
    const auto perOrder = [&](double bytes) { return bytes / static_cast<double>(orders); };
    const double listNodes = static_cast<double>(log.smallBlocks[4] * 64);
    const double hashNodes = static_cast<double>(log.smallBlocks[3] * 48);
    const double levelNodes = static_cast<double>(log.smallBlocks[5] * 80);
    const double bucketArray = static_cast<double>(buckets * sizeof(void*));
    const double total = listNodes + hashNodes + levelNodes + bucketArray;
    std::printf("  measured: %.1f bytes per order = %.1f list nodes + %.1f hash nodes + %.1f "
                "price levels + %.1f hash buckets\n",
                perOrder(total), perOrder(listNodes), perOrder(hashNodes), perOrder(levelNodes),
                perOrder(bucketArray));
    std::printf("  overhead: %.1f bytes per order are not the Order itself (%.0f%%)\n",
                perOrder(total) - sizeof(Order), 100 * (1 - sizeof(Order) / perOrder(total)));
}

std::uintptr_t addressOf(const void* pointer) {
    return reinterpret_cast<std::uintptr_t>(pointer);
}

constexpr std::uintptr_t lineBytes = 128;
constexpr std::uintptr_t pageBytes = 16'384;

template <typename Levels>
void collectDistances(const Levels& levels, std::vector<double>& distances, double& sameLine,
                      double& samePage) {
    for (const auto& [price, level] : levels) {
        for (auto it = level.orders.begin(); std::next(it) != level.orders.end(); ++it) {
            const std::uintptr_t here = addressOf(&*it);
            const std::uintptr_t next = addressOf(&*std::next(it));
            distances.push_back(static_cast<double>(here > next ? here - next : next - here));
            sameLine += here / lineBytes == next / lineBytes ? 1 : 0;
            samePage += here / pageBytes == next / pageBytes ? 1 : 0;
        }
    }
}

void printListLocality(const MirrorBook& book) {
    std::vector<double> distances;
    double sameLine = 0;
    double samePage = 0;
    collectDistances(book.bids, distances, sameLine, samePage);
    collectDistances(book.asks, distances, sameLine, samePage);
    const auto pairs = static_cast<double>(distances.size());
    std::printf("  next order of the same level: median distance %.0f KB, same cache line %.1f%%, "
                "same page %.1f%%\n",
                median(distances) / 1'024, 100 * sameLine / pairs, 100 * samePage / pairs);
}

// The bucket array is private, so its cache line is not included. It is one more.
void printPlacesPerCancel(const MirrorBook& book) {
    double lines = 0;
    double pages = 0;
    const void* previous = nullptr;
    for (auto it = book.orders.begin(); it != book.orders.end(); ++it) {
        const auto [level, location] = it->second;
        std::vector<const void*> places{&*it, &*location};
        if (previous != nullptr) places.push_back(previous);
        if (std::next(it) != book.orders.end()) places.push_back(&*std::next(it));
        if (location != level->orders.begin()) places.push_back(&*std::prev(location));
        if (std::next(location) != level->orders.end()) places.push_back(&*std::next(location));

        std::set<std::uintptr_t> distinctLines;
        std::set<std::uintptr_t> distinctPages;
        for (const void* place : places) {
            distinctLines.insert(addressOf(place) / lineBytes);
            distinctPages.insert(addressOf(place) / pageBytes);
        }
        lines += static_cast<double>(distinctLines.size());
        pages += static_cast<double>(distinctPages.size());
        previous = &*it;
    }
    const auto orders = static_cast<double>(book.orders.size());
    std::printf("  one cancel uses %.1f different cache lines on %.1f different pages, plus the "
                "hash bucket\n",
                lines / orders, pages / orders);
}

void printBook(std::size_t orders, std::size_t levels) {
    allocationLogEnabled = true;
    CancelFlow<MirrorBook> flow{orders, levels};
    allocationLogEnabled = false;

    std::printf("%zu orders, %zu levels per side, new book\n", orders, levels);
    printHashTable(flow.book().orders);
    printMemory(orders, flow.book().orders.bucket_count());
    printListLocality(flow.book());
    printPlacesPerCancel(flow.book());

    flow.age();
    std::printf("%zu orders, %zu levels per side, after replacing random orders\n", orders, levels);
    printHashTable(flow.book().orders);
    printListLocality(flow.book());
    printPlacesPerCancel(flow.book());
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        const char* usage = "memory_layout [<orders> <levels per side>]";
        const std::size_t orders = numberArgument(argc, argv, 1, usage);
        printBook(orders, numberArgument(argc, argv, 2, usage));
        return 0;
    }
    printTypes();
    std::printf("\nEstimate per order: list node (2 pointers + Order) %zu, hash node (pointer + "
                "hash + value) %zu, one bucket pointer %zu\n",
                2 * sizeof(void*) + sizeof(Order),
                sizeof(void*) + sizeof(std::size_t) + sizeof(OrderIndex::value_type),
                sizeof(void*));
}
