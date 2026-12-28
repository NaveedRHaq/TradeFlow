#include "tradeflow/price_level.hpp"

#include <stdexcept>
#include <utility>

namespace tradeflow {

OrderQueue::iterator PriceLevel::addOrder(Order order) {
    if (order.isFilled())
        throw std::invalid_argument("Cannot add a filled order");

    auto location = orders.insert(
        orders.end(), std::move(order)
    );

    totalQuantity += location->getRemainingQuantity();

    return location;
}

void PriceLevel::removeOrder(OrderQueue::iterator location) {
    totalQuantity -= location->getRemainingQuantity();
    orders.erase(location);
}

void PriceLevel::fillOrder(OrderQueue::iterator location, Quantity quantity) {
    location->fill(quantity);
    totalQuantity -= quantity;
}

}  // namespace tradeflow
