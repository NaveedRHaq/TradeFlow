#pragma once

#include "tradeflow/order.hpp"
#include "tradeflow/types.hpp"

#include <cstdint>
#include <list>

namespace tradeflow {

using OrderQueue = std::list<Order>;

struct PriceLevel {
    OrderQueue orders;
    std::uint64_t totalQuantity{0};

    OrderQueue::iterator addOrder(Order order);
    void removeOrder(OrderQueue::iterator location);
    void fillOrder(OrderQueue::iterator location, Quantity quantity);
    bool empty() const { return orders.empty(); }
};

}  // namespace tradeflow
