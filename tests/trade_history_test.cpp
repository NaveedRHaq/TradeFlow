#include "test_harness.hpp"

#include "tradeflow/trade.hpp"
#include "tradeflow/trade_history.hpp"

namespace {

using tradeflow::Trade;
using tradeflow::TradeHistory;
using tradeflow::Trades;

Trade makeTrade(tradeflow::OrderId buyId,
                tradeflow::OrderId sellId,
                tradeflow::Price price,
                tradeflow::Quantity quantity) {
    return Trade{
        .buyOrderId = buyId, .sellOrderId = sellId, .price = price, .quantity = quantity};
}

void new_history_is_empty() {
    const TradeHistory history;
    CHECK(history.getTradeCount() == 0);
    CHECK(history.getTrades().empty());
    CHECK(!history.getLastTradedPrice().has_value());
}

void recorded_trade_keeps_all_its_fields() {
    TradeHistory history;
    history.recordTrades({makeTrade(1, 2, 100, 5)});

    REQUIRE(history.getTradeCount() == 1);
    const Trade& trade = history.getTrades()[0];
    CHECK(trade.buyOrderId == 1);
    CHECK(trade.sellOrderId == 2);
    CHECK(trade.price == 100);
    CHECK(trade.quantity == 5);
}

void later_trades_are_added_after_earlier_ones() {
    TradeHistory history;
    history.recordTrades({makeTrade(1, 2, 100, 5), makeTrade(1, 3, 101, 6)});
    history.recordTrades({makeTrade(4, 5, 99, 7)});

    REQUIRE(history.getTradeCount() == 3);
    CHECK(history.getTrades()[0].price == 100);
    CHECK(history.getTrades()[1].price == 101);
    CHECK(history.getTrades()[2].price == 99);
}

void last_price_is_from_the_newest_trade() {
    TradeHistory history;

    history.recordTrades({makeTrade(1, 2, 100, 5), makeTrade(1, 3, 105, 5)});
    CHECK(history.getLastTradedPrice() == 105);

    history.recordTrades({makeTrade(4, 5, 98, 5)});
    CHECK(history.getLastTradedPrice() == 98);
}

void recording_no_trades_changes_nothing() {
    TradeHistory history;
    history.recordTrades({makeTrade(1, 2, 100, 5)});

    history.recordTrades(Trades{});

    CHECK(history.getTradeCount() == 1);
    CHECK(history.getLastTradedPrice() == 100);
}

}  // namespace

int main() {
    RUN_TEST(new_history_is_empty);
    RUN_TEST(recorded_trade_keeps_all_its_fields);
    RUN_TEST(later_trades_are_added_after_earlier_ones);
    RUN_TEST(last_price_is_from_the_newest_trade);
    RUN_TEST(recording_no_trades_changes_nothing);
    return test::finish();
}
