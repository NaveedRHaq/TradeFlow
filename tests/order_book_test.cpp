#include "test_harness.hpp"

#include "tradeflow/order.hpp"
#include "tradeflow/order_book.hpp"
#include "tradeflow/trade_history.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using tradeflow::Order;
using tradeflow::OrderBook;
using tradeflow::OrderId;
using tradeflow::OrderType;
using tradeflow::Price;
using tradeflow::Quantity;
using tradeflow::Side;
using tradeflow::TimeInForce;
using tradeflow::Trade;
using tradeflow::TradeHistory;
using tradeflow::Trades;

Order limitBuy(OrderId id, Price price, Quantity quantity, TimeInForce tif = TimeInForce::GTC) {
    return Order{OrderType::Limit, tif, id, Side::Buy, price, quantity};
}

Order limitSell(OrderId id, Price price, Quantity quantity, TimeInForce tif = TimeInForce::GTC) {
    return Order{OrderType::Limit, tif, id, Side::Sell, price, quantity};
}

Order marketBuy(OrderId id, Quantity quantity) {
    return Order{OrderType::Market, TimeInForce::FAK, id, Side::Buy, std::nullopt, quantity};
}

Order marketSell(OrderId id, Quantity quantity) {
    return Order{OrderType::Market, TimeInForce::FAK, id, Side::Sell, std::nullopt, quantity};
}

// The order IDs in one side of a snapshot, front of the queue first.
std::vector<OrderId> idsOf(const std::vector<Order>& orders) {
    std::vector<OrderId> ids;
    for (const Order& order : orders) {
        ids.push_back(order.getOrderId());
    }
    return ids;
}

std::uint64_t totalRemaining(const std::vector<Order>& orders) {
    std::uint64_t total = 0;
    for (const Order& order : orders) {
        total += order.getRemainingQuantity();
    }
    return total;
}

bool sameTrade(const Trade& a, const Trade& b) {
    return a.buyOrderId == b.buyOrderId && a.sellOrderId == b.sellOrderId &&
           a.price == b.price && a.quantity == b.quantity;
}

// --------------------------------------------------
// Resting orders and best prices
// --------------------------------------------------

void book_is_move_only() {
    static_assert(!std::is_copy_constructible_v<OrderBook>);
    static_assert(!std::is_copy_assignable_v<OrderBook>);
    static_assert(std::is_move_constructible_v<OrderBook>);
    static_assert(std::is_move_assignable_v<OrderBook>);
}

void empty_book_has_no_best_price() {
    const OrderBook book;
    CHECK(!book.getBestBid().has_value());
    CHECK(!book.getBestAsk().has_value());
    CHECK(book.empty());
    CHECK(book.getOrderCount() == 0);
    CHECK(!book.containsOrder(1));
}

void resting_orders_set_best_prices() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 4)).empty());
    CHECK(book.addOrder(limitSell(2, 110, 6)).empty());

    CHECK(book.getBestBid() == 100);
    CHECK(book.getBestAsk() == 110);
    CHECK(book.containsOrder(1));
    CHECK(book.getOrderCount() == 2);
    CHECK(!book.empty());
}

void best_bid_is_highest_and_best_ask_is_lowest() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 1)).empty());
    CHECK(book.addOrder(limitBuy(2, 125, 1)).empty());
    CHECK(book.addOrder(limitBuy(3, 112, 1)).empty());
    CHECK(book.getBestBid() == 125);

    CHECK(book.cancelOrder(2));
    CHECK(book.getBestBid() == 112);
    CHECK(book.cancelOrder(3));
    CHECK(book.getBestBid() == 100);
    CHECK(book.cancelOrder(1));
    CHECK(!book.getBestBid().has_value());

    CHECK(book.addOrder(limitSell(4, 120, 1)).empty());
    CHECK(book.addOrder(limitSell(5, 90, 1)).empty());
    CHECK(book.addOrder(limitSell(6, 105, 1)).empty());
    CHECK(book.getBestAsk() == 90);
    CHECK(book.cancelOrder(5));
    CHECK(book.getBestAsk() == 105);

    // The newly exposed price is also the one that trades next.
    const Trades trades = book.addOrder(marketBuy(7, 1));
    REQUIRE(trades.size() == 1);
    CHECK(trades[0].sellOrderId == 6);
    CHECK(trades[0].price == 105);

    CHECK(book.getBestAsk() == 120);
    CHECK(book.cancelOrder(4));
    CHECK(!book.getBestAsk().has_value());
}

void limits_that_do_not_cross_do_not_trade() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 5)).empty());
    CHECK(book.addOrder(limitSell(2, 102, 5)).empty());

    // One tick short of the best price on the other side.
    CHECK(book.addOrder(limitBuy(3, 101, 5)).empty());
    CHECK(book.addOrder(limitSell(4, 102, 5)).empty());

    CHECK(book.getOrderCount() == 4);
    CHECK(book.getBestBid() == 101);
    CHECK(book.getBestAsk() == 102);
}

// --------------------------------------------------
// Incoming buys
// --------------------------------------------------

void same_price_matches_in_fifo_order() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 5)).empty());
    CHECK(book.addOrder(limitSell(2, 100, 5)).empty());
    CHECK(book.addOrder(limitSell(3, 100, 5)).empty());

    const Trades trades = book.addOrder(limitBuy(4, 100, 7));
    REQUIRE(trades.size() == 2);
    CHECK(trades[0].sellOrderId == 1);
    CHECK(trades[0].quantity == 5);
    CHECK(trades[1].sellOrderId == 2);
    CHECK(trades[1].quantity == 2);
    CHECK(trades[0].price == 100);

    CHECK(!book.containsOrder(1));
    CHECK(book.containsOrder(2));
    CHECK(book.containsOrder(3));
    CHECK(book.getBestAsk() == 100);
}

void better_price_matches_before_worse_price() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 102, 5)).empty());
    CHECK(book.addOrder(limitSell(2, 100, 5)).empty());
    CHECK(book.addOrder(limitSell(3, 101, 5)).empty());

    const Trades trades = book.addOrder(limitBuy(4, 102, 6));
    REQUIRE(trades.size() == 2);
    CHECK(trades[0].sellOrderId == 2);
    CHECK(trades[0].price == 100);
    CHECK(trades[1].sellOrderId == 3);
    CHECK(trades[1].price == 101);
    CHECK(book.getBestAsk() == 101);
}

void crossed_limit_trades_at_the_resting_price() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 5)).empty());
    const Trades trades = book.addOrder(limitBuy(2, 105, 5));
    REQUIRE(trades.size() == 1);
    CHECK(trades[0].price == 100);
    CHECK(trades[0].buyOrderId == 2);
    CHECK(trades[0].sellOrderId == 1);
    CHECK(book.empty());
}

void buy_stops_at_its_limit_price() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 2)).empty());
    CHECK(book.addOrder(limitSell(2, 101, 2)).empty());
    CHECK(book.addOrder(limitSell(3, 105, 2)).empty());

    const Trades trades = book.addOrder(limitBuy(4, 101, 10));
    REQUIRE(trades.size() == 2);
    CHECK(trades[0].price == 100);
    CHECK(trades[1].price == 101);

    // The remaining 6 rest at the limit price; the ask at 105 is untouched.
    CHECK(book.getBestBid() == 101);
    CHECK(book.getBestAsk() == 105);
    const auto snapshot = book.getSnapshot();
    REQUIRE(snapshot.bids.size() == 1);
    CHECK(snapshot.bids[0].getOrderId() == 4);
    CHECK(snapshot.bids[0].getRemainingQuantity() == 6);
}

// --------------------------------------------------
// Incoming sells
// --------------------------------------------------

void partial_fill_keeps_time_priority() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 10)).empty());
    CHECK(book.addOrder(limitBuy(2, 100, 10)).empty());

    const Trades first = book.addOrder(limitSell(3, 100, 4));
    REQUIRE(first.size() == 1);
    CHECK(first[0].buyOrderId == 1);
    CHECK(first[0].quantity == 4);

    const auto snapshot = book.getSnapshot();
    REQUIRE(snapshot.bids.size() == 2);
    CHECK(snapshot.bids[0].getOrderId() == 1);
    CHECK(snapshot.bids[0].getRemainingQuantity() == 6);
    CHECK(snapshot.bids[1].getOrderId() == 2);

    // Order 1 is still first in line, so the next sell finishes it off.
    const Trades second = book.addOrder(limitSell(4, 100, 8));
    REQUIRE(second.size() == 2);
    CHECK(second[0].buyOrderId == 1);
    CHECK(second[0].quantity == 6);
    CHECK(second[1].buyOrderId == 2);
    CHECK(second[1].quantity == 2);
}

void sell_matches_highest_bid_first() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 98, 5)).empty());
    CHECK(book.addOrder(limitBuy(2, 100, 5)).empty());
    CHECK(book.addOrder(limitBuy(3, 99, 5)).empty());

    const Trades trades = book.addOrder(limitSell(4, 98, 6));
    REQUIRE(trades.size() == 2);
    CHECK(trades[0].buyOrderId == 2);
    CHECK(trades[0].price == 100);
    CHECK(trades[0].quantity == 5);
    CHECK(trades[1].buyOrderId == 3);
    CHECK(trades[1].price == 99);
    CHECK(trades[1].quantity == 1);
    CHECK(book.getBestBid() == 99);
}

void crossed_sell_trades_at_the_resting_price() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 105, 5)).empty());
    const Trades trades = book.addOrder(limitSell(2, 100, 5));
    REQUIRE(trades.size() == 1);
    CHECK(trades[0].price == 105);
    CHECK(trades[0].buyOrderId == 1);
    CHECK(trades[0].sellOrderId == 2);
    CHECK(book.empty());
}

void sell_stops_at_its_limit_price() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 105, 2)).empty());
    CHECK(book.addOrder(limitBuy(2, 104, 2)).empty());
    CHECK(book.addOrder(limitBuy(3, 100, 2)).empty());

    const Trades trades = book.addOrder(limitSell(4, 104, 10));
    REQUIRE(trades.size() == 2);
    CHECK(trades[0].price == 105);
    CHECK(trades[1].price == 104);

    CHECK(book.getBestAsk() == 104);
    CHECK(book.getBestBid() == 100);
    const auto snapshot = book.getSnapshot();
    REQUIRE(snapshot.asks.size() == 1);
    CHECK(snapshot.asks[0].getOrderId() == 4);
    CHECK(snapshot.asks[0].getRemainingQuantity() == 6);
}

// --------------------------------------------------
// GTC and FAK remainders
// --------------------------------------------------

void gtc_remainder_rests_and_fak_remainder_is_cancelled() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 3)).empty());

    const Trades gtc = book.addOrder(limitBuy(2, 100, 5, TimeInForce::GTC));
    REQUIRE(gtc.size() == 1);
    CHECK(gtc[0].quantity == 3);
    CHECK(book.containsOrder(2));
    CHECK(book.getBestBid() == 100);
    CHECK(!book.getBestAsk().has_value());

    CHECK(book.cancelOrder(2));
    CHECK(book.addOrder(limitSell(3, 100, 3)).empty());

    const Trades fak = book.addOrder(limitBuy(4, 100, 5, TimeInForce::FAK));
    REQUIRE(fak.size() == 1);
    CHECK(fak[0].quantity == 3);
    CHECK(!book.containsOrder(4));
    CHECK(book.empty());
}

void sell_gtc_remainder_rests_and_fak_remainder_is_cancelled() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 3)).empty());

    const Trades gtc = book.addOrder(limitSell(2, 100, 5, TimeInForce::GTC));
    REQUIRE(gtc.size() == 1);
    CHECK(gtc[0].quantity == 3);
    CHECK(book.containsOrder(2));
    CHECK(book.getBestAsk() == 100);
    CHECK(!book.getBestBid().has_value());

    CHECK(book.cancelOrder(2));
    CHECK(book.addOrder(limitBuy(3, 100, 3)).empty());

    const Trades fak = book.addOrder(limitSell(4, 100, 5, TimeInForce::FAK));
    REQUIRE(fak.size() == 1);
    CHECK(fak[0].quantity == 3);
    CHECK(!book.containsOrder(4));
    CHECK(book.empty());
}

void fak_that_does_not_cross_is_discarded() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 5)).empty());
    CHECK(book.addOrder(limitSell(2, 110, 5)).empty());

    CHECK(book.addOrder(limitBuy(3, 109, 5, TimeInForce::FAK)).empty());
    CHECK(book.addOrder(limitSell(4, 101, 5, TimeInForce::FAK)).empty());

    CHECK(book.getOrderCount() == 2);
    CHECK(book.getBestBid() == 100);
    CHECK(book.getBestAsk() == 110);
}

// --------------------------------------------------
// Market orders
// --------------------------------------------------

void market_order_walks_the_book_and_does_not_rest() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 2)).empty());
    CHECK(book.addOrder(limitSell(2, 101, 2)).empty());
    CHECK(book.addOrder(limitSell(3, 105, 2)).empty());

    const Trades trades = book.addOrder(marketBuy(4, 5));
    REQUIRE(trades.size() == 3);
    CHECK(trades[0].price == 100);
    CHECK(trades[1].price == 101);
    CHECK(trades[2].price == 105);
    CHECK(trades[2].quantity == 1);
    CHECK(!book.containsOrder(4));
    CHECK(book.getBestAsk() == 105);

    const auto snapshot = book.getSnapshot();
    REQUIRE(snapshot.asks.size() == 1);
    CHECK(snapshot.asks[0].getRemainingQuantity() == 1);
}

void market_sell_walks_down_the_bids() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 95, 2)).empty());
    CHECK(book.addOrder(limitBuy(2, 100, 2)).empty());

    const Trades trades = book.addOrder(marketSell(3, 3));
    REQUIRE(trades.size() == 2);
    CHECK(trades[0].price == 100);
    CHECK(trades[0].buyOrderId == 2);
    CHECK(trades[0].sellOrderId == 3);
    CHECK(trades[1].price == 95);
    CHECK(trades[1].quantity == 1);
    CHECK(book.getBestBid() == 95);
    CHECK(!book.containsOrder(3));
}

void market_order_larger_than_the_book_discards_the_rest() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 2)).empty());

    const Trades trades = book.addOrder(marketBuy(2, 50));
    REQUIRE(trades.size() == 1);
    CHECK(trades[0].quantity == 2);
    CHECK(book.empty());
    CHECK(!book.getBestBid().has_value());
}

void market_order_with_no_liquidity_returns_no_trades() {
    OrderBook book;
    CHECK(book.addOrder(marketSell(1, 5)).empty());
    CHECK(book.empty());
}

// --------------------------------------------------
// Cancelling and rejected orders
// --------------------------------------------------

void cancel_removes_only_that_order() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 1)).empty());
    CHECK(book.addOrder(limitBuy(2, 99, 2)).empty());
    CHECK(book.addOrder(limitSell(3, 110, 3)).empty());

    CHECK(!book.cancelOrder(99));
    CHECK(book.cancelOrder(1));
    CHECK(!book.cancelOrder(1));
    CHECK(book.getBestBid() == 99);
    CHECK(book.getBestAsk() == 110);
    CHECK(book.getOrderCount() == 2);
}

void cancelled_order_loses_its_place_in_the_queue() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 5)).empty());
    CHECK(book.addOrder(limitSell(2, 100, 5)).empty());
    CHECK(book.addOrder(limitSell(3, 100, 5)).empty());
    CHECK(book.cancelOrder(2));

    const Trades trades = book.addOrder(limitBuy(4, 100, 10));
    REQUIRE(trades.size() == 2);
    CHECK(trades[0].sellOrderId == 1);
    CHECK(trades[1].sellOrderId == 3);
    CHECK(book.empty());
}

void thousands_of_orders_at_one_price_keep_their_order() {
    constexpr OrderId orderCount = 5000;
    constexpr OrderId firstCancelled = 2001;
    constexpr OrderId lastCancelled = 3000;

    OrderBook book;
    std::vector<OrderId> expectedIds;    // orders that should survive the cancels
    std::uint64_t expectedTotal = 0;     // their total quantity
    std::uint64_t cancelledTotal = 0;
    Quantity quantityBeforeGap = 0;      // total quantity of orders 1 to 2000

    for (OrderId id = 1; id <= orderCount; ++id) {
        const auto quantity = static_cast<Quantity>(id % 5 + 1);
        REQUIRE(book.addOrder(limitSell(id, 100, quantity)).empty());

        if (id >= firstCancelled && id <= lastCancelled) {
            cancelledTotal += quantity;
            continue;
        }
        expectedIds.push_back(id);
        expectedTotal += quantity;
        if (id < firstCancelled) {
            quantityBeforeGap += quantity;
        }
    }

    CHECK(book.getOrderCount() == orderCount);
    CHECK(totalRemaining(book.getSnapshot().asks) == expectedTotal + cancelledTotal);

    for (OrderId id = firstCancelled; id <= lastCancelled; ++id) {
        REQUIRE(book.cancelOrder(id));
    }

    const auto afterCancels = book.getSnapshot();
    CHECK(book.getOrderCount() == expectedIds.size());
    CHECK(idsOf(afterCancels.asks) == expectedIds);
    CHECK(totalRemaining(afterCancels.asks) == expectedTotal);

    // Fill everything before the gap, plus 1 from the first order after it.
    const Trades first = book.addOrder(limitBuy(orderCount + 1, 100, quantityBeforeGap + 1));
    REQUIRE(first.size() == 2001);

    // Then sweep up the rest with a market order bigger than the book.
    const Trades second = book.addOrder(marketBuy(orderCount + 2, 1'000'000));
    REQUIRE(second.size() == 2000);

    std::vector<OrderId> filledIds;
    std::uint64_t filledTotal = 0;
    for (const Trade& trade : first) {
        filledIds.push_back(trade.sellOrderId);
        filledTotal += trade.quantity;
    }
    CHECK(first.back().sellOrderId == lastCancelled + 1);
    CHECK(first.back().quantity == 1);

    // The partly filled order is still at the front, so it trades again first.
    CHECK(second.front().sellOrderId == lastCancelled + 1);
    filledIds.pop_back();
    for (const Trade& trade : second) {
        filledIds.push_back(trade.sellOrderId);
        filledTotal += trade.quantity;
    }

    CHECK(filledIds == expectedIds);
    CHECK(filledTotal == expectedTotal);
    CHECK(book.empty());
    CHECK(!book.getBestAsk().has_value());
}

void partly_filled_order_can_be_cancelled_but_a_filled_one_cannot() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 5)).empty());
    CHECK(book.addOrder(limitSell(2, 100, 5)).empty());
    CHECK(book.addOrder(limitBuy(3, 100, 7)).size() == 2);

    CHECK(!book.cancelOrder(1));
    CHECK(book.cancelOrder(2));
    CHECK(book.empty());
    CHECK(!book.getBestAsk().has_value());
}

void duplicate_live_id_is_rejected() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 5)).empty());
    CHECK_THROWS(book.addOrder(limitBuy(1, 101, 5)), std::invalid_argument);
    CHECK(book.getBestBid() == 100);
    CHECK(book.getOrderCount() == 1);
}

void duplicate_id_is_rejected_before_it_can_trade() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 5)).empty());

    // This sell would cross order 1 if it were accepted.
    CHECK_THROWS(book.addOrder(limitSell(1, 100, 5)), std::invalid_argument);

    CHECK(book.getTradeHistory().getTradeCount() == 0);
    CHECK(book.getOrderCount() == 1);
    CHECK(book.getBestBid() == 100);
    CHECK(!book.getBestAsk().has_value());
}

void partly_filled_order_is_not_accepted_as_new() {
    OrderBook book;
    Order order = limitBuy(1, 100, 5);
    order.fill(1);

    CHECK_THROWS(book.addOrder(order), std::invalid_argument);
    CHECK(book.empty());
}

// --------------------------------------------------
// Snapshot, trade history and moving
// --------------------------------------------------

void snapshot_of_an_empty_book_is_empty() {
    const OrderBook book;
    const auto snapshot = book.getSnapshot();
    CHECK(snapshot.bids.empty());
    CHECK(snapshot.asks.empty());
    CHECK(snapshot.sequenceNumber == 0);
}

void snapshot_lists_best_prices_first() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 99, 1)).empty());
    CHECK(book.addOrder(limitBuy(2, 100, 2)).empty());
    CHECK(book.addOrder(limitSell(3, 111, 3)).empty());
    CHECK(book.addOrder(limitSell(4, 110, 4)).empty());

    const auto snapshot = book.getSnapshot();
    REQUIRE(snapshot.bids.size() == 2);
    CHECK(snapshot.bids[0].getOrderId() == 2);
    CHECK(snapshot.bids[1].getOrderId() == 1);
    REQUIRE(snapshot.asks.size() == 2);
    CHECK(snapshot.asks[0].getOrderId() == 4);
    CHECK(snapshot.asks[1].getOrderId() == 3);
    CHECK(snapshot.sequenceNumber == 4);
}

void snapshot_keeps_fifo_order_within_a_price() {
    OrderBook book;

    // The IDs are out of order on purpose: arrival order decides, not the ID.
    CHECK(book.addOrder(limitBuy(3, 100, 5)).empty());
    CHECK(book.addOrder(limitBuy(1, 100, 6)).empty());
    CHECK(book.addOrder(limitBuy(2, 100, 7)).empty());
    CHECK(book.addOrder(limitSell(6, 110, 5)).empty());
    CHECK(book.addOrder(limitSell(4, 110, 6)).empty());
    CHECK(book.addOrder(limitSell(5, 110, 7)).empty());

    const std::vector<OrderId> bidOrder{3, 1, 2};
    const std::vector<OrderId> askOrder{6, 4, 5};

    const auto before = book.getSnapshot();
    CHECK(idsOf(before.bids) == bidOrder);
    CHECK(idsOf(before.asks) == askOrder);

    // Partly fill the front order on each side. It must keep its place.
    CHECK(book.addOrder(marketSell(7, 2)).size() == 1);
    CHECK(book.addOrder(marketBuy(8, 4)).size() == 1);

    const auto after = book.getSnapshot();
    CHECK(idsOf(after.bids) == bidOrder);
    CHECK(idsOf(after.asks) == askOrder);

    REQUIRE(after.bids.size() == 3);
    CHECK(after.bids[0].getRemainingQuantity() == 3);
    CHECK(after.bids[1].getRemainingQuantity() == 6);
    CHECK(after.bids[2].getRemainingQuantity() == 7);
    REQUIRE(after.asks.size() == 3);
    CHECK(after.asks[0].getRemainingQuantity() == 1);
    CHECK(after.asks[1].getRemainingQuantity() == 6);
    CHECK(after.asks[2].getRemainingQuantity() == 7);
}

void snapshot_does_not_change_after_later_trades() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 5)).empty());
    CHECK(book.addOrder(limitBuy(2, 99, 6)).empty());
    CHECK(book.addOrder(limitSell(3, 110, 7)).empty());

    const auto snapshot = book.getSnapshot();

    // Fill order 1, partly fill orders 2 and 3, then add a new order.
    CHECK(book.addOrder(marketSell(4, 8)).size() == 2);
    CHECK(book.addOrder(marketBuy(5, 2)).size() == 1);
    CHECK(book.addOrder(limitBuy(6, 105, 1)).empty());

    // The book has moved on...
    const auto later = book.getSnapshot();
    const std::vector<OrderId> laterBids{6, 2};
    CHECK(idsOf(later.bids) == laterBids);
    CHECK(later.sequenceNumber == 7);

    // ...but the earlier snapshot still shows the old state.
    REQUIRE(snapshot.bids.size() == 2);
    CHECK(snapshot.bids[0].getOrderId() == 1);
    CHECK(snapshot.bids[0].getPrice() == 100);
    CHECK(snapshot.bids[0].getRemainingQuantity() == 5);
    CHECK(snapshot.bids[1].getOrderId() == 2);
    CHECK(snapshot.bids[1].getPrice() == 99);
    CHECK(snapshot.bids[1].getRemainingQuantity() == 6);
    REQUIRE(snapshot.asks.size() == 1);
    CHECK(snapshot.asks[0].getOrderId() == 3);
    CHECK(snapshot.asks[0].getPrice() == 110);
    CHECK(snapshot.asks[0].getRemainingQuantity() == 7);
    CHECK(snapshot.sequenceNumber == 3);
}

void sequence_number_rises_whenever_the_book_changes() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 5)).empty());
    const auto afterRest = book.getSnapshot().sequenceNumber;

    // Fully filled, so this order never rests, but order 1 shrinks.
    CHECK(book.addOrder(limitBuy(2, 100, 2)).size() == 1);
    const auto afterTrade = book.getSnapshot().sequenceNumber;
    CHECK(afterTrade == afterRest + 1);

    CHECK(book.cancelOrder(1));
    const auto afterCancel = book.getSnapshot().sequenceNumber;
    CHECK(afterCancel > afterTrade);

    CHECK(!book.cancelOrder(1));
    CHECK(book.addOrder(marketBuy(3, 5)).empty());
    CHECK(book.getSnapshot().sequenceNumber == afterCancel);
}

void sequence_number_rises_once_per_trade() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 2)).empty());
    CHECK(book.addOrder(limitSell(2, 100, 3)).empty());
    CHECK(book.addOrder(limitSell(3, 101, 4)).empty());
    CHECK(book.getSnapshot().sequenceNumber == 3);

    // One incoming order, three trades across two prices, nothing left to rest.
    CHECK(book.addOrder(limitBuy(4, 101, 7)).size() == 3);
    CHECK(book.getSnapshot().sequenceNumber == 6);

    // One trade. Discarding the FAK remainder does not change the book.
    CHECK(book.addOrder(limitBuy(5, 101, 10, TimeInForce::FAK)).size() == 1);
    CHECK(book.getSnapshot().sequenceNumber == 7);
}

void sequence_number_counts_fills_and_the_resting_remainder() {
    OrderBook book;
    CHECK(book.addOrder(limitBuy(1, 100, 2)).empty());
    CHECK(book.addOrder(limitBuy(2, 99, 3)).empty());
    CHECK(book.getSnapshot().sequenceNumber == 2);

    // Two trades (+2), then the remaining 4 rest (+1).
    CHECK(book.addOrder(limitSell(3, 99, 9)).size() == 2);
    CHECK(book.containsOrder(3));
    CHECK(book.getSnapshot().sequenceNumber == 5);

    CHECK(book.cancelOrder(3));
    CHECK(book.getSnapshot().sequenceNumber == 6);
}

void trade_history_records_fills() {
    OrderBook book;
    TradeHistory history;

    CHECK(history.getTradeCount() == 0);
    CHECK(!history.getLastTradedPrice().has_value());

    CHECK(book.addOrder(limitSell(1, 100, 4)).empty());
    const Trades trades = book.addOrder(limitBuy(2, 101, 4));
    history.recordTrades(trades);

    REQUIRE(history.getTradeCount() == 1);
    CHECK(history.getLastTradedPrice() == 100);
    CHECK(history.getTrades()[0].buyOrderId == 2);
    CHECK(history.getTrades()[0].sellOrderId == 1);
    CHECK(history.getTrades()[0].quantity == 4);
}

void book_records_its_own_trades() {
    OrderBook book;
    CHECK(book.addOrder(limitSell(1, 100, 4)).empty());
    CHECK(book.addOrder(limitSell(2, 101, 4)).empty());
    CHECK(book.getTradeHistory().getTradeCount() == 0);

    CHECK(book.addOrder(limitBuy(3, 101, 8)).size() == 2);
    CHECK(book.getTradeHistory().getTradeCount() == 2);
    CHECK(book.getTradeHistory().getLastTradedPrice() == 101);
}

void trade_history_equals_all_returned_trades_in_order() {
    OrderBook book;
    Trades expected;

    const std::vector<Order> incoming{
        limitSell(1, 100, 5),
        limitSell(2, 101, 5),
        limitBuy(3, 101, 7),   // trades with 1, then 2
        limitBuy(4, 99, 4),    // rests without trading
        limitSell(5, 99, 6),   // trades with 4, then rests
        marketBuy(6, 4),       // trades with 5, then 2
    };

    for (const Order& order : incoming) {
        const Trades returned = book.addOrder(order);
        expected.insert(expected.end(), returned.begin(), returned.end());
        CHECK(book.getTradeHistory().getTradeCount() == expected.size());
    }

    // Neither a cancel nor a rejected order adds a trade.
    CHECK_THROWS(book.addOrder(limitBuy(2, 101, 1)), std::invalid_argument);
    CHECK(book.cancelOrder(2));

    REQUIRE(expected.size() == 5);
    const Trades& history = book.getTradeHistory().getTrades();
    REQUIRE(history.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CHECK(sameTrade(history[i], expected[i]));
    }
}

void move_keeps_resting_orders() {
    OrderBook original;
    CHECK(original.addOrder(limitBuy(1, 100, 4)).empty());
    CHECK(original.addOrder(limitSell(2, 110, 7)).empty());

    OrderBook moved = std::move(original);
    CHECK(moved.getBestBid() == 100);
    CHECK(moved.getBestAsk() == 110);
    CHECK(moved.cancelOrder(1));
    CHECK(!moved.getBestBid().has_value());
    CHECK(moved.getBestAsk() == 110);
    CHECK(moved.getOrderCount() == 1);
}

void move_assignment_replaces_the_old_contents() {
    // The old book has better prices on both sides, so leftovers would show up.
    OrderBook target;
    CHECK(target.addOrder(limitBuy(1, 105, 3)).empty());
    CHECK(target.addOrder(limitSell(2, 108, 3)).empty());
    CHECK(target.addOrder(marketBuy(3, 1)).size() == 1);

    OrderBook source;
    CHECK(source.addOrder(limitBuy(11, 100, 4)).empty());
    CHECK(source.addOrder(limitSell(12, 110, 7)).empty());
    CHECK(source.addOrder(limitSell(13, 110, 5)).empty());
    CHECK(source.addOrder(marketBuy(14, 2)).size() == 1);

    target = std::move(source);

    CHECK(!target.containsOrder(1));
    CHECK(!target.containsOrder(2));
    CHECK(!target.cancelOrder(1));

    const auto snapshot = target.getSnapshot();
    const std::vector<OrderId> movedBids{11};
    const std::vector<OrderId> movedAsks{12, 13};
    CHECK(idsOf(snapshot.bids) == movedBids);
    CHECK(idsOf(snapshot.asks) == movedAsks);
    CHECK(snapshot.sequenceNumber == 4);
    CHECK(target.getOrderCount() == 3);
    CHECK(target.getBestBid() == 100);
    CHECK(target.getBestAsk() == 110);
    CHECK(target.getTradeHistory().getTradeCount() == 1);
    CHECK(target.getTradeHistory().getLastTradedPrice() == 110);

    // The moved-in orders can still be cancelled and matched.
    CHECK(target.cancelOrder(11));
    CHECK(!target.getBestBid().has_value());

    const Trades trades = target.addOrder(limitBuy(15, 110, 6));
    REQUIRE(trades.size() == 2);
    CHECK(trades[0].sellOrderId == 12);
    CHECK(trades[0].quantity == 5);
    CHECK(trades[1].sellOrderId == 13);
    CHECK(trades[1].quantity == 1);

    CHECK(target.cancelOrder(13));
    CHECK(target.empty());
}

}  // namespace

int main() {
    RUN_TEST(book_is_move_only);
    RUN_TEST(empty_book_has_no_best_price);
    RUN_TEST(resting_orders_set_best_prices);
    RUN_TEST(best_bid_is_highest_and_best_ask_is_lowest);
    RUN_TEST(limits_that_do_not_cross_do_not_trade);

    RUN_TEST(same_price_matches_in_fifo_order);
    RUN_TEST(better_price_matches_before_worse_price);
    RUN_TEST(crossed_limit_trades_at_the_resting_price);
    RUN_TEST(buy_stops_at_its_limit_price);

    RUN_TEST(partial_fill_keeps_time_priority);
    RUN_TEST(sell_matches_highest_bid_first);
    RUN_TEST(crossed_sell_trades_at_the_resting_price);
    RUN_TEST(sell_stops_at_its_limit_price);

    RUN_TEST(gtc_remainder_rests_and_fak_remainder_is_cancelled);
    RUN_TEST(sell_gtc_remainder_rests_and_fak_remainder_is_cancelled);
    RUN_TEST(fak_that_does_not_cross_is_discarded);

    RUN_TEST(market_order_walks_the_book_and_does_not_rest);
    RUN_TEST(market_sell_walks_down_the_bids);
    RUN_TEST(market_order_larger_than_the_book_discards_the_rest);
    RUN_TEST(market_order_with_no_liquidity_returns_no_trades);

    RUN_TEST(cancel_removes_only_that_order);
    RUN_TEST(cancelled_order_loses_its_place_in_the_queue);
    RUN_TEST(thousands_of_orders_at_one_price_keep_their_order);
    RUN_TEST(partly_filled_order_can_be_cancelled_but_a_filled_one_cannot);
    RUN_TEST(duplicate_live_id_is_rejected);
    RUN_TEST(duplicate_id_is_rejected_before_it_can_trade);
    RUN_TEST(partly_filled_order_is_not_accepted_as_new);

    RUN_TEST(snapshot_of_an_empty_book_is_empty);
    RUN_TEST(snapshot_lists_best_prices_first);
    RUN_TEST(snapshot_keeps_fifo_order_within_a_price);
    RUN_TEST(snapshot_does_not_change_after_later_trades);
    RUN_TEST(sequence_number_rises_whenever_the_book_changes);
    RUN_TEST(sequence_number_rises_once_per_trade);
    RUN_TEST(sequence_number_counts_fills_and_the_resting_remainder);
    RUN_TEST(trade_history_records_fills);
    RUN_TEST(book_records_its_own_trades);
    RUN_TEST(trade_history_equals_all_returned_trades_in_order);
    RUN_TEST(move_keeps_resting_orders);
    RUN_TEST(move_assignment_replaces_the_old_contents);
    return test::finish();
}
