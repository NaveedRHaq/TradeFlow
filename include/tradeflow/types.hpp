#pragma once

#include <cstdint>

namespace tradeflow {

enum class OrderType {
    Limit,
    Market
};

enum class TimeInForce {
    GTC,  // Good Till Cancelled
    FAK   // Fill And Kill
};

enum class Side {
    Buy,
    Sell
};

using Price = std::int32_t;
using Quantity = std::uint32_t;
using OrderId = std::uint64_t;

}  // namespace tradeflow
