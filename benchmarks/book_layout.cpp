#include "book_layout.hpp"

#include <algorithm>

namespace bench {

using tradeflow::Price;
using tradeflow::Side;

namespace {

constexpr Price middlePrice = 100'000;

Price awayFromMiddle(Side side, std::size_t ticks) {
    const Price distance = static_cast<Price>(ticks);
    return side == Side::Buy ? middlePrice - distance : middlePrice + distance;
}

}  // namespace

std::uint64_t randomBetween(Random& random, std::uint64_t low, std::uint64_t high) {
    return low + random() % (high - low + 1);
}

std::size_t levelsPerSide(std::size_t orders) {
    if (orders <= 100) return 10;       //   5 orders per level on average
    if (orders <= 1'000) return 25;     //  20
    if (orders <= 10'000) return 100;   //  50
    if (orders <= 100'000) return 250;  // 200
    return 1'000;                       // 500
}

Price regularPrice(Side side, std::size_t level) {
    return awayFromMiddle(side, 2 * level + 2);
}

Price priceBetweenLevels(Side side, std::size_t level) {
    return awayFromMiddle(side, 2 * level + 1);
}

std::size_t randomLevel(Random& random, std::size_t count) {
    const std::uint64_t first = randomBetween(random, 0, count - 1);
    const std::uint64_t second = randomBetween(random, 0, count - 1);
    return static_cast<std::size_t>(std::min(first, second));
}

std::size_t batchSizeFor(std::size_t depth) {
    return std::clamp<std::size_t>(depth / 10, 10, 1'000);
}

}  // namespace bench
