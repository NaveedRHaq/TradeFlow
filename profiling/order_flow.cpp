#include "order_flow.hpp"

namespace profiling {

using namespace tradeflow;

std::uint64_t randomBetween(Random& random, std::uint64_t low, std::uint64_t high) {
    return low + random() % (high - low + 1);
}

Price levelPrice(Side side, std::size_t level) {
    constexpr Price middle = 100'000;
    const auto distance = static_cast<Price>(2 * level + 2);
    return side == Side::Buy ? middle - distance : middle + distance;
}

Order limitOrder(OrderId id, Side side, Price price, Quantity quantity) {
    return Order{OrderType::Limit, TimeInForce::GTC, id, side, price, quantity};
}

std::vector<OrderId> idsOf(const std::vector<Order>& orders) {
    std::vector<OrderId> ids;
    ids.reserve(orders.size());
    for (const Order& order : orders) ids.push_back(order.getOrderId());
    return ids;
}

}  // namespace profiling
