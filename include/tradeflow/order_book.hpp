#pragma once

#include "tradeflow/price_level.hpp"
#include "tradeflow/trade.hpp"
#include "tradeflow/types.hpp"
#include "tradeflow/trade_history.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace tradeflow {

struct OrderEntry {
    PriceLevel* level;
    OrderQueue::iterator location;
};

struct OrderBookSnapshot {
    std::vector<Order> bids;
    std::vector<Order> asks;
    std::uint64_t sequenceNumber{0};
};

using Bids = std::map<Price, PriceLevel, std::greater<Price>>;
using Asks = std::map<Price, PriceLevel, std::less<Price>>;
using OrderIndex = std::unordered_map<OrderId, OrderEntry>;

class OrderBook {
public:
    OrderBook() = default;

    // Prevent invalid copies of internal pointers and iterators.
    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;

    OrderBook(OrderBook&&) = default;
    OrderBook& operator=(OrderBook&&) = default;

    // --------------------------------------------------
    // Order management
    // --------------------------------------------------

    Trades addOrder(Order order);
    bool cancelOrder(OrderId orderId);

    // --------------------------------------------------
    // Market data
    // --------------------------------------------------

    std::optional<Price> getBestBid() const;
    std::optional<Price> getBestAsk() const;
    OrderBookSnapshot getSnapshot() const;
    const TradeHistory& getTradeHistory() const { return trade_history_; }

    // --------------------------------------------------
    // Book statistics
    // --------------------------------------------------

    std::size_t getOrderCount() const {
        return orders_.size();
    }

    bool empty() const {
        return orders_.empty();
    }

    bool containsOrder(OrderId orderId) const {
        return orders_.contains(orderId);
    }

private:
    // --------------------------------------------------
    // Matching logic
    // --------------------------------------------------

    Trades matchOrders(Order& order);

    template <typename Levels>
    Trades matchAgainst(Order& order, Levels& opposite);

    bool canMatch(const Order& order) const;

    // --------------------------------------------------
    // Resting order management
    // --------------------------------------------------

    void addRestingOrder(Order order);

    // --------------------------------------------------
    // Book state
    // --------------------------------------------------

    Bids bids_;
    Asks asks_;
    OrderIndex orders_;
    
    TradeHistory trade_history_;

    std::uint64_t sequenceNumber_{0};
};

} // namespace tradeflow