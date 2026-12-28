#pragma once

#include "tradeflow/types.hpp"

#include <optional>

namespace tradeflow {

class Order {
public:
    Order(OrderType orderType,
          TimeInForce timeInForce,
          OrderId orderId,
          Side side,
          std::optional<Price> price,
          Quantity quantity);

    OrderId getOrderId() const { return orderId_; }
    OrderType getOrderType() const { return orderType_; }
    TimeInForce getTimeInForce() const { return timeInForce_; }
    Side getSide() const { return side_; }
    std::optional<Price> getPrice() const { return price_; }
    Quantity getInitialQuantity() const { return initialQuantity_; }
    Quantity getRemainingQuantity() const { return remainingQuantity_; }
    Quantity getFilledQuantity() const { return initialQuantity_ - remainingQuantity_; }
    bool isFilled() const { return remainingQuantity_ == 0; }

    void fill(Quantity quantity);

private:
    OrderType orderType_;
    TimeInForce timeInForce_;
    OrderId orderId_;
    Side side_;
    std::optional<Price> price_;
    Quantity initialQuantity_;
    Quantity remainingQuantity_;
};

}  // namespace tradeflow
