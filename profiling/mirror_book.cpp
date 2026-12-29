#include "mirror_book.hpp"

#include "measure.hpp"

namespace profiling {

using namespace tradeflow;

void MirrorBook::add(const Order& order) {
    const Price price = order.getPrice().value();
    PriceLevel& level = order.getSide() == Side::Buy ? bids[price] : asks[price];
    const auto location = level.addOrder(order);
    require(orders.emplace(order.getOrderId(), OrderEntry{&level, location}).second,
            "an order id was used twice");
}

bool MirrorBook::cancel(OrderId id) {
    const auto it = orders.find(id);
    if (it == orders.end()) return false;

    const OrderEntry entry = it->second;
    const Side side = entry.location->getSide();
    const Price price = entry.location->getPrice().value();
    orders.erase(it);
    entry.level->removeOrder(entry.location);
    if (entry.level->empty()) eraseLevel(side, price);
    return true;
}

void MirrorBook::eraseLevel(Side side, Price price) {
    if (side == Side::Buy) {
        bids.erase(price);
    } else {
        asks.erase(price);
    }
}

OrderBookSnapshot MirrorBook::snapshot() const {
    OrderBookSnapshot result{};
    for (const auto& [price, level] : bids) {
        result.bids.insert(result.bids.end(), level.orders.begin(), level.orders.end());
    }
    for (const auto& [price, level] : asks) {
        result.asks.insert(result.asks.end(), level.orders.begin(), level.orders.end());
    }
    return result;
}

void EngineBook::add(const Order& order) {
    require(book.addOrder(order).empty(), "an order that should rest has traded");
}

}  // namespace profiling
