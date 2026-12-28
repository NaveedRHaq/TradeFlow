#pragma once

#include "tradeflow/types.hpp"

#include <vector>

namespace tradeflow {

struct Trade {
    OrderId buyOrderId;
    OrderId sellOrderId;
    Price price;
    Quantity quantity;
};

using Trades = std::vector<Trade>;

}  // namespace tradeflow
