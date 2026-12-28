#include "tradeflow/order_book.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace tradeflow {

// --------------------------------------------------
// Order management
// --------------------------------------------------

Trades OrderBook::addOrder(Order order) {
    if (containsOrder(order.getOrderId()))
        throw std::invalid_argument("Duplicate order ID");

    if (order.getFilledQuantity() != 0)
        throw std::invalid_argument("Expected a new order");

    // Match against existing resting orders.
    Trades trades = matchOrders(order);

    // Only unfilled GTC orders can rest on the book.
    if (!order.isFilled() &&
        order.getTimeInForce() == TimeInForce::GTC) {
        addRestingOrder(std::move(order));
    }

    // Any remaining FAK quantity is discarded.
    trade_history_.recordTrades(trades);

    return trades;
}

bool OrderBook::cancelOrder(OrderId orderId) {
    auto it = orders_.find(orderId);

    if (it == orders_.end())
        return false;

    OrderEntry entry = it->second;

    // Retrieve information before invalidating the iterator.
    Side side = entry.location->getSide();
    Price price = entry.location->getPrice().value();

    // Remove from the order index.
    orders_.erase(it);

    // Remove from the price level.
    entry.level->removeOrder(entry.location);

    // Remove empty price levels.
    if (entry.level->empty()) {
        if (side == Side::Buy)
            bids_.erase(price);
        else
            asks_.erase(price);
    }

    ++sequenceNumber_;

    return true;
}

// --------------------------------------------------
// Market data
// --------------------------------------------------

std::optional<Price> OrderBook::getBestBid() const {
    if (bids_.empty())
        return std::nullopt;

    return bids_.begin()->first;
}

std::optional<Price> OrderBook::getBestAsk() const {
    if (asks_.empty())
        return std::nullopt;

    return asks_.begin()->first;
}

// TODO: Implement getSnapshot().

// --------------------------------------------------
// Matching logic
// --------------------------------------------------

template <typename Levels>
Trades OrderBook::matchAgainst(Order& order, Levels& opposite) {
    Trades trades;

    const bool isBuy = order.getSide() == Side::Buy;

    while (!order.isFilled() && !opposite.empty()) {
        auto it = opposite.begin();

        const Price price = it->first;
        PriceLevel& level = it->second;

        // Check price compatibility for limit orders.
        if ((order.getOrderType() == OrderType::Limit) &&
            (isBuy ? price > order.getPrice().value()
                   : price < order.getPrice().value())) {
            break;
        }

        // Retrieve the oldest resting order.
        auto restingIt = level.orders.begin();
        Order& restingOrder = *restingIt;

        // Calculate executable quantity.
        const Quantity quantity = std::min(
            order.getRemainingQuantity(),
            restingOrder.getRemainingQuantity()
        );

        // Generate trade.
        trades.push_back(Trade{
            .buyOrderId = isBuy
                ? order.getOrderId()
                : restingOrder.getOrderId(),

            .sellOrderId = isBuy
                ? restingOrder.getOrderId()
                : order.getOrderId(),

            .price = price,
            .quantity = quantity
        });

        // Update quantities.
        order.fill(quantity);
        level.fillOrder(restingIt, quantity);

        // Remove fully filled resting orders.
        if (restingOrder.isFilled()) {
            orders_.erase(restingOrder.getOrderId());
            level.removeOrder(restingIt);
        }

        // Remove empty price levels.
        if (level.empty()) {
            opposite.erase(it);
        }

        ++sequenceNumber_;
    }

    return trades;
}

Trades OrderBook::matchOrders(Order& order) {
    if (!canMatch(order)) {
        return {};
    }

    if (order.getSide() == Side::Buy) {
        return matchAgainst(order, asks_);
    }

    return matchAgainst(order, bids_);
}

bool OrderBook::canMatch(const Order& order) const {
    if (order.isFilled())
        return false;

    const bool isBuy = order.getSide() == Side::Buy;

    const auto bestPrice = isBuy
        ? getBestAsk()
        : getBestBid();

    if (!bestPrice.has_value())
        return false;

    if (order.getOrderType() == OrderType::Market)
        return true;

    return isBuy
        ? *bestPrice <= order.getPrice().value()
        : *bestPrice >= order.getPrice().value();
}

// --------------------------------------------------
// Resting order management
// --------------------------------------------------

void OrderBook::addRestingOrder(Order order) {
    if (order.getOrderType() != OrderType::Limit ||
        order.getTimeInForce() != TimeInForce::GTC ||
        !order.getPrice().has_value() ||
        order.isFilled()) {
        throw std::logic_error("Invalid resting order");
    }

    OrderId id = order.getOrderId();
    Price price = order.getPrice().value();
    Side side = order.getSide();

    // Find or create the appropriate price level.
    PriceLevel& level = side == Side::Buy
        ? bids_[price]
        : asks_[price];

    auto location = level.orders.end();

    try {
        // Insert into the FIFO queue.
        location = level.addOrder(std::move(order));

        // Register the order's location in the index.
        auto [it, inserted] = orders_.emplace(
            id, OrderEntry{&level, location}
        );

        if (!inserted)
            throw std::logic_error("Duplicate resting order ID");

    } catch (...) {
        // Roll back insertion if registration fails.
        if (location != level.orders.end())
            level.removeOrder(location);

        if (level.empty()) {
            if (side == Side::Buy)
                bids_.erase(price);
            else
                asks_.erase(price);
        }

        throw;
    }

    ++sequenceNumber_;
}

OrderBookSnapshot OrderBook::getSnapshot() const {
    OrderBookSnapshot snapshot{};

    for (const auto& [price, level] : bids_) {
        snapshot.bids.insert(
            snapshot.bids.end(),
            level.orders.begin(),
            level.orders.end()
        );
    }

    for (const auto& [price, level] : asks_) {
        snapshot.asks.insert(
            snapshot.asks.end(),
            level.orders.begin(),
            level.orders.end()
        );
    }

    snapshot.sequenceNumber = sequenceNumber_;

    return snapshot;
}


} // namespace tradeflow