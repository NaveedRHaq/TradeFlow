#include "test_harness.hpp"

#include "tradeflow/order.hpp"

#include <optional>
#include <stdexcept>

namespace {

using tradeflow::Order;
using tradeflow::OrderType;
using tradeflow::Side;
using tradeflow::TimeInForce;

void new_limit_order_stores_its_fields() {
    const Order order{OrderType::Limit, TimeInForce::GTC, 7, Side::Sell, 100, 10};

    CHECK(order.getOrderId() == 7);
    CHECK(order.getOrderType() == OrderType::Limit);
    CHECK(order.getTimeInForce() == TimeInForce::GTC);
    CHECK(order.getSide() == Side::Sell);
    CHECK(order.getPrice() == 100);
    CHECK(order.getInitialQuantity() == 10);
    CHECK(order.getRemainingQuantity() == 10);
    CHECK(order.getFilledQuantity() == 0);
    CHECK(!order.isFilled());
}

void new_market_order_has_no_price() {
    const Order order{OrderType::Market, TimeInForce::FAK, 8, Side::Buy, std::nullopt, 5};

    CHECK(order.getOrderType() == OrderType::Market);
    CHECK(order.getTimeInForce() == TimeInForce::FAK);
    CHECK(order.getSide() == Side::Buy);
    CHECK(!order.getPrice().has_value());
    CHECK(order.getRemainingQuantity() == 5);
}

void zero_quantity_is_rejected() {
    CHECK_THROWS(Order(OrderType::Limit, TimeInForce::GTC, 1, Side::Buy, 100, 0),
                 std::invalid_argument);
    CHECK_THROWS(Order(OrderType::Market, TimeInForce::FAK, 1, Side::Buy, std::nullopt, 0),
                 std::invalid_argument);
}

void limit_order_needs_a_positive_price() {
    CHECK_THROWS(Order(OrderType::Limit, TimeInForce::GTC, 1, Side::Buy, std::nullopt, 5),
                 std::invalid_argument);
    CHECK_THROWS(Order(OrderType::Limit, TimeInForce::GTC, 1, Side::Buy, 0, 5),
                 std::invalid_argument);
    CHECK_THROWS(Order(OrderType::Limit, TimeInForce::GTC, 1, Side::Sell, -1, 5),
                 std::invalid_argument);
}

void market_order_cannot_have_a_price() {
    CHECK_THROWS(Order(OrderType::Market, TimeInForce::FAK, 1, Side::Buy, 100, 5),
                 std::invalid_argument);
}

void market_order_cannot_be_gtc() {
    CHECK_THROWS(Order(OrderType::Market, TimeInForce::GTC, 1, Side::Buy, std::nullopt, 5),
                 std::invalid_argument);
}

void partial_fills_add_up_until_filled() {
    Order order{OrderType::Limit, TimeInForce::GTC, 1, Side::Buy, 100, 10};

    order.fill(4);
    CHECK(order.getFilledQuantity() == 4);
    CHECK(order.getRemainingQuantity() == 6);
    CHECK(order.getInitialQuantity() == 10);
    CHECK(!order.isFilled());

    order.fill(6);
    CHECK(order.getFilledQuantity() == 10);
    CHECK(order.getRemainingQuantity() == 0);
    CHECK(order.isFilled());
}

void overfill_throws_and_changes_nothing() {
    Order order{OrderType::Limit, TimeInForce::GTC, 1, Side::Buy, 100, 10};
    order.fill(4);

    CHECK_THROWS(order.fill(7), std::logic_error);
    CHECK(order.getRemainingQuantity() == 6);
    CHECK(order.getFilledQuantity() == 4);
}

}  // namespace

int main() {
    RUN_TEST(new_limit_order_stores_its_fields);
    RUN_TEST(new_market_order_has_no_price);
    RUN_TEST(zero_quantity_is_rejected);
    RUN_TEST(limit_order_needs_a_positive_price);
    RUN_TEST(market_order_cannot_have_a_price);
    RUN_TEST(market_order_cannot_be_gtc);
    RUN_TEST(partial_fills_add_up_until_filled);
    RUN_TEST(overfill_throws_and_changes_nothing);
    return test::finish();
}
