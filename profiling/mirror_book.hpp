#pragma once

#include "tradeflow/order_book.hpp"

#include <cstddef>

namespace profiling {

// The containers of OrderBook are private, so its steps cannot be timed one by one.
// This book is made of the same public types and repeats the same calls in the same
// order, but everything is open. It never matches orders.
struct MirrorBook {
    tradeflow::Bids bids;
    tradeflow::Asks asks;
    tradeflow::OrderIndex orders;

    void add(const tradeflow::Order& order);
    bool cancel(tradeflow::OrderId id);  // the same steps as OrderBook::cancelOrder
    void eraseLevel(tradeflow::Side side, tradeflow::Price price);
    tradeflow::OrderBookSnapshot snapshot() const;  // the same as OrderBook::getSnapshot
};

// Gives the real engine the same interface.
struct EngineBook {
    tradeflow::OrderBook book;

    void add(const tradeflow::Order& order);
    bool cancel(tradeflow::OrderId id) { return book.cancelOrder(id); }
};

}  // namespace profiling
