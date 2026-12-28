#include "tradeflow/trade_history.hpp"

namespace tradeflow {

void TradeHistory::recordTrades(const Trades& trades) {
    trades_.insert(trades_.end(), trades.begin(), trades.end());
}

const Trades& TradeHistory::getTrades() const {
    return trades_;
}

std::optional<Price> TradeHistory::getLastTradedPrice() const {
    if (trades_.empty()) {
        return std::nullopt;
    }
    return trades_.back().price;
}

std::size_t TradeHistory::getTradeCount() const {
    return trades_.size();
}

}  // namespace tradeflow
