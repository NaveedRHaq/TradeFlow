#include "test_harness.hpp"

#include "tradeflow/order.hpp"
#include "tradeflow/price_level.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>

namespace {

using tradeflow::Order;
using tradeflow::OrderId;
using tradeflow::OrderType;
using tradeflow::PriceLevel;
using tradeflow::Quantity;
using tradeflow::Side;
using tradeflow::TimeInForce;

Order buyAt100(OrderId id, Quantity quantity) {
    return Order{OrderType::Limit, TimeInForce::GTC, id, Side::Buy, 100, quantity};
}

void new_level_is_empty() {
    const PriceLevel level;
    CHECK(level.empty());
    CHECK(level.totalQuantity == 0);
}

void add_returns_the_location_of_the_new_order() {
    PriceLevel level;
    level.addOrder(buyAt100(1, 5));
    const auto location = level.addOrder(buyAt100(2, 3));

    CHECK(location->getOrderId() == 2);
    CHECK(!level.empty());
    CHECK(level.orders.size() == 2);
    CHECK(level.totalQuantity == 8);
}

void orders_are_kept_in_fifo_order() {
    PriceLevel level;
    level.addOrder(buyAt100(1, 5));
    level.addOrder(buyAt100(2, 5));
    level.addOrder(buyAt100(3, 5));

    REQUIRE(level.orders.size() == 3);
    auto it = level.orders.begin();
    CHECK(it->getOrderId() == 1);
    ++it;
    CHECK(it->getOrderId() == 2);
    ++it;
    CHECK(it->getOrderId() == 3);
}

void removing_from_the_middle_keeps_the_others_in_order() {
    PriceLevel level;
    level.addOrder(buyAt100(1, 5));
    const auto middle = level.addOrder(buyAt100(2, 3));
    level.addOrder(buyAt100(3, 4));

    level.removeOrder(middle);

    CHECK(level.totalQuantity == 9);
    REQUIRE(level.orders.size() == 2);
    CHECK(level.orders.front().getOrderId() == 1);
    CHECK(level.orders.back().getOrderId() == 3);
}

void removing_the_last_order_empties_the_level() {
    PriceLevel level;
    const auto only = level.addOrder(buyAt100(1, 5));

    level.removeOrder(only);

    CHECK(level.empty());
    CHECK(level.totalQuantity == 0);
}

void partial_fill_reduces_total_and_keeps_position() {
    PriceLevel level;
    const auto first = level.addOrder(buyAt100(1, 5));
    level.addOrder(buyAt100(2, 3));

    level.fillOrder(first, 2);

    CHECK(first->getRemainingQuantity() == 3);
    CHECK(level.totalQuantity == 6);
    REQUIRE(level.orders.size() == 2);
    CHECK(level.orders.front().getOrderId() == 1);
}

void removing_a_partly_filled_order_subtracts_only_what_remained() {
    PriceLevel level;
    const auto first = level.addOrder(buyAt100(1, 5));
    level.addOrder(buyAt100(2, 3));

    level.fillOrder(first, 2);
    level.removeOrder(first);

    CHECK(level.totalQuantity == 3);
}

void full_fill_then_remove_leaves_the_other_order() {
    PriceLevel level;
    const auto first = level.addOrder(buyAt100(1, 5));
    level.addOrder(buyAt100(2, 3));

    level.fillOrder(first, 5);
    CHECK(first->isFilled());
    CHECK(level.totalQuantity == 3);

    level.removeOrder(first);
    CHECK(level.totalQuantity == 3);
    REQUIRE(level.orders.size() == 1);
    CHECK(level.orders.front().getOrderId() == 2);
}

void overfill_throws_and_keeps_the_total() {
    PriceLevel level;
    const auto location = level.addOrder(buyAt100(1, 5));

    CHECK_THROWS(level.fillOrder(location, 6), std::logic_error);
    CHECK(location->getRemainingQuantity() == 5);
    CHECK(level.totalQuantity == 5);
}

void filled_order_cannot_be_added() {
    PriceLevel level;
    Order order = buyAt100(1, 5);
    order.fill(5);

    CHECK_THROWS(level.addOrder(order), std::invalid_argument);
    CHECK(level.empty());
    CHECK(level.totalQuantity == 0);
}

void total_can_exceed_the_largest_single_quantity() {
    // Quantity is 32-bit; a total stored in 32 bits would wrap around here.
    constexpr Quantity largest = std::numeric_limits<Quantity>::max();
    PriceLevel level;
    level.addOrder(buyAt100(1, largest));
    level.addOrder(buyAt100(2, largest));

    CHECK(level.totalQuantity == std::uint64_t{largest} * 2);
}

}  // namespace

int main() {
    RUN_TEST(new_level_is_empty);
    RUN_TEST(add_returns_the_location_of_the_new_order);
    RUN_TEST(orders_are_kept_in_fifo_order);
    RUN_TEST(removing_from_the_middle_keeps_the_others_in_order);
    RUN_TEST(removing_the_last_order_empties_the_level);
    RUN_TEST(partial_fill_reduces_total_and_keeps_position);
    RUN_TEST(removing_a_partly_filled_order_subtracts_only_what_remained);
    RUN_TEST(full_fill_then_remove_leaves_the_other_order);
    RUN_TEST(overfill_throws_and_keeps_the_total);
    RUN_TEST(filled_order_cannot_be_added);
    RUN_TEST(total_can_exceed_the_largest_single_quantity);
    return test::finish();
}
