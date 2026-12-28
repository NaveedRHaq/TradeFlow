#pragma once

#include "tradeflow/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <random>

// Where orders rest in a benchmark book, and the random numbers that decide it.

namespace bench {

inline constexpr std::array<std::size_t, 5> bookSizes{100, 1'000, 10'000, 100'000, 1'000'000};

enum class IdOrder {
    Sequential,  // 1, 2, 3, ...
    Random       // every id is different, but they are in no order
};

struct BookShape {
    std::size_t orders;
    std::size_t levelsPerSide;
    IdOrder ids{IdOrder::Sequential};
};

// The number of levels grows with the number of orders.
BookShape standardShape(std::size_t orders, IdOrder ids = IdOrder::Sequential);

using Random = std::mt19937_64;
inline constexpr std::uint64_t seed = 20261228;

// Uses the raw output of the generator, because the standard distributions may
// give different numbers with another standard library.
std::uint64_t randomBetween(Random& random, std::uint64_t low, std::uint64_t high);

// Same number of orders, different numbers of levels.
inline constexpr std::array<BookShape, 5> levelSweepShapes{{
    {100'000, 50}, {100'000, 250}, {100'000, 1'000}, {100'000, 5'000}, {100'000, 25'000}}};

// Same number of levels, different numbers of orders.
inline constexpr std::array<BookShape, 6> depthSweepShapes{{
    {100'000, 1'000}, {200'000, 1'000}, {300'000, 1'000},
    {500'000, 1'000}, {750'000, 1'000}, {1'000'000, 1'000}}};

// Order id number `number`. Different numbers always give different ids.
tradeflow::OrderId orderId(std::uint64_t number, IdOrder ids);

// Level 0 is the best price of a side. Regular levels are two ticks apart, which
// leaves a free price next to each of them for orders that create a new level.
tradeflow::Price regularPrice(tradeflow::Side side, std::size_t level);
tradeflow::Price priceBetweenLevels(tradeflow::Side side, std::size_t level);

// A level from 0 to count - 1. Levels near the best price are more likely.
std::size_t randomLevel(Random& random, std::size_t count);

// Number of operations between two restorations of the book: at most 10% of it.
std::size_t batchSizeFor(std::size_t depth);

}  // namespace bench
