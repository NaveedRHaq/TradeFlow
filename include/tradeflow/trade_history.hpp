#pragma once

#include "tradeflow/trade.hpp"
#include "tradeflow/types.hpp"

#include <cstddef>
#include <optional>

namespace tradeflow {

class TradeHistory {
public:
    void recordTrades(const Trades& trades);

    const Trades& getTrades() const;
    std::optional<Price> getLastTradedPrice() const;
    std::size_t getTradeCount() const;

private:
    Trades trades_;
};

}  // namespace tradeflow
