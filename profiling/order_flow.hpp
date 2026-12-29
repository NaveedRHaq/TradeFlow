#pragma once

#include "measure.hpp"
#include "tradeflow/order.hpp"
#include "tradeflow/types.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>

// The orders of the workloads. The same seed gives the same orders in every run.

namespace profiling {

using Random = std::mt19937_64;
inline constexpr std::uint64_t seed = 20261228;

std::uint64_t randomBetween(Random& random, std::uint64_t low, std::uint64_t high);

// Level 0 is the best price of a side.
tradeflow::Price levelPrice(tradeflow::Side side, std::size_t level);

tradeflow::Order limitOrder(tradeflow::OrderId id, tradeflow::Side side,
                            tradeflow::Price price, tradeflow::Quantity quantity);

template <typename T>
void shuffle(Random& random, std::vector<T>& values) {
    for (std::size_t i = values.size(); i > 1; --i) {
        std::swap(values[i - 1], values[randomBetween(random, 0, i - 1)]);
    }
}

// Keeps a book at a fixed number of resting orders while random ones are cancelled.
// It makes the same random choices as the Cancellation benchmark, so the book and
// its memory are comparable. `Book` is EngineBook or MirrorBook.
template <typename Book>
class CancelFlow {
public:
    CancelFlow(std::size_t orders, std::size_t levelsPerSide) {
        live_.reserve(orders);
        for (std::size_t i = 0; i < orders; ++i) {
            const auto side = i % 2 == 0 ? tradeflow::Side::Buy : tradeflow::Side::Sell;
            const std::size_t level = i / 2 < levelsPerSide ? i / 2 : randomLevel(levelsPerSide);
            const auto quantity = static_cast<tradeflow::Quantity>(randomBetween(random_, 1, 100));
            live_.push_back(limitOrder(nextId_++, side, levelPrice(side, level), quantity));
            book_.add(live_.back());
        }
    }

    // Replaces random orders, so that the memory of the book is as mixed up as after
    // a long time of trading.
    void age() {
        for (std::size_t i = 0; i < 3 * live_.size(); ++i) {
            tradeflow::Order& order = live_[randomBetween(random_, 0, live_.size() - 1)];
            require(book_.cancel(order.getOrderId()), "an order to replace was not found");
            order = equalOrder(order);
            book_.add(order);
        }
    }

    // Chooses random orders. The caller has to cancel them.
    std::vector<tradeflow::Order> choose(std::size_t count) {
        require(count <= live_.size(), "cannot choose more orders than are live");
        std::vector<tradeflow::Order> chosen;
        chosen.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            std::swap(live_[randomBetween(random_, 0, live_.size() - 1)], live_.back());
            chosen.push_back(live_.back());
            live_.pop_back();
        }
        return chosen;
    }

    // Adds an equal order for every cancelled one.
    __attribute__((noinline)) void refill(const std::vector<tradeflow::Order>& cancelled) {
        for (const tradeflow::Order& order : cancelled) {
            live_.push_back(equalOrder(order));
            book_.add(live_.back());
        }
    }

    Book& book() { return book_; }

private:
    // Levels near the best price are more likely.
    std::size_t randomLevel(std::size_t count) {
        const std::uint64_t first = randomBetween(random_, 0, count - 1);
        const std::uint64_t second = randomBetween(random_, 0, count - 1);
        return std::min(first, second);
    }

    tradeflow::Order equalOrder(const tradeflow::Order& old) {
        return limitOrder(nextId_++, old.getSide(), old.getPrice().value(),
                          old.getInitialQuantity());
    }

    Random random_{seed};
    tradeflow::OrderId nextId_{1};
    std::vector<tradeflow::Order> live_;
    Book book_;
};

std::vector<tradeflow::OrderId> idsOf(const std::vector<tradeflow::Order>& orders);

}  // namespace profiling
