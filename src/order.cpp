#include "tradeflow/order.hpp"

#include <stdexcept>

namespace tradeflow {

Order::Order(OrderType orderType,
             TimeInForce timeInForce,
             OrderId orderId,
             Side side,
             std::optional<Price> price,
             Quantity quantity)
    : orderType_{orderType},
      timeInForce_{timeInForce},
      orderId_{orderId},
      side_{side},
      price_{price},
      initialQuantity_{quantity},
      remainingQuantity_{quantity} {
    if (quantity == 0) {
        throw std::invalid_argument("Quantity must be positive");
    }

    if (orderType == OrderType::Limit && (!price || *price <= 0)) {
        throw std::invalid_argument("Limit orders require a positive price");
    }

    if (orderType == OrderType::Market && price) {
        throw std::invalid_argument("Market orders cannot have a limit price");
    }

    if (orderType == OrderType::Market && timeInForce == TimeInForce::GTC) {
        throw std::invalid_argument("Market orders cannot be GTC");
    }
}

void Order::fill(Quantity quantity) {
    if (quantity > remainingQuantity_) {
        throw std::logic_error("Cannot fill more than remaining quantity");
    }
    remainingQuantity_ -= quantity;
}

}  // namespace tradeflow
