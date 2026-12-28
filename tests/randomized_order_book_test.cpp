#include "test_harness.hpp"

#include "tradeflow/order.hpp"
#include "tradeflow/order_book.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <random>
#include <vector>

// Sends random orders and cancels to one OrderBook and checks the rules of the
// book after every single operation. The seed is fixed, so every run is the same.
//
// The test keeps its own notes (see TestState) about what it submitted and what
// was traded or cancelled. It never copies the matching logic of the engine.

namespace {

using tradeflow::Order;
using tradeflow::OrderBook;
using tradeflow::OrderBookSnapshot;
using tradeflow::OrderId;
using tradeflow::OrderType;
using tradeflow::Price;
using tradeflow::Quantity;
using tradeflow::Side;
using tradeflow::TimeInForce;
using tradeflow::Trade;
using tradeflow::Trades;

constexpr std::uint64_t seed = 20261228;
constexpr std::size_t operationCount = 100'000;

// Buys and sells overlap only from 100 to 103. Many orders cross, but enough of
// them rest to keep a few dozen orders in the book. With the same range for both
// sides, the book is nearly always empty and the checks have little to look at.
constexpr Price lowestBuyPrice = 93;
constexpr Price highestBuyPrice = 103;
constexpr Price lowestSellPrice = 100;
constexpr Price highestSellPrice = 110;

constexpr Quantity largestLimitQuantity = 20;
constexpr Quantity largestMarketQuantity = 10;

constexpr std::uint64_t gtcPercent = 80;         // the other limit orders are FAK
constexpr std::uint64_t cancelLivePercent = 80;  // the other cancels use an old or unknown id

// --------------------------------------------------
// Random operations
// --------------------------------------------------

enum class Action { LimitBuy, LimitSell, MarketBuy, MarketSell, Cancel };

struct Operation {
    Action action{Action::Cancel};
    OrderId id{0};

    // Not used by Cancel. Market orders have no price.
    TimeInForce timeInForce{TimeInForce::FAK};
    std::optional<Price> price;
    Quantity quantity{0};
};

using Random = std::mt19937_64;

// std::uniform_int_distribution may give different numbers with another standard
// library, so the raw output of the generator is used instead.
std::uint64_t randomBetween(Random& random, std::uint64_t low, std::uint64_t high) {
    return low + random() % (high - low + 1);
}

bool randomChance(Random& random, std::uint64_t percent) {
    return randomBetween(random, 1, 100) <= percent;
}

Action randomAction(Random& random) {
    const std::uint64_t roll = randomBetween(random, 1, 100);
    if (roll <= 25) return Action::LimitBuy;    // 25%
    if (roll <= 50) return Action::LimitSell;   // 25%
    if (roll <= 60) return Action::MarketBuy;   // 10%
    if (roll <= 70) return Action::MarketSell;  // 10%
    return Action::Cancel;                      // 30%
}

bool isLimit(Action action) {
    return action == Action::LimitBuy || action == Action::LimitSell;
}

Side sideOf(Action action) {
    const bool isBuy = action == Action::LimitBuy || action == Action::MarketBuy;
    return isBuy ? Side::Buy : Side::Sell;
}

Order makeOrder(const Operation& operation) {
    const OrderType type = isLimit(operation.action) ? OrderType::Limit : OrderType::Market;
    return Order{type,
                 operation.timeInForce,
                 operation.id,
                 sideOf(operation.action),
                 operation.price,
                 operation.quantity};
}

void printOperation(const Operation& operation) {
    switch (operation.action) {
        case Action::LimitBuy:   std::cerr << "limit buy"; break;
        case Action::LimitSell:  std::cerr << "limit sell"; break;
        case Action::MarketBuy:  std::cerr << "market buy"; break;
        case Action::MarketSell: std::cerr << "market sell"; break;
        case Action::Cancel:     std::cerr << "cancel"; break;
    }

    std::cerr << ", id " << operation.id;
    if (operation.action == Action::Cancel) {
        return;
    }
    std::cerr << (operation.timeInForce == TimeInForce::GTC ? ", GTC" : ", FAK");
    if (operation.price) {
        std::cerr << ", price " << *operation.price;
    }
    std::cerr << ", quantity " << operation.quantity;
}

// --------------------------------------------------
// What the test knows
// --------------------------------------------------

struct SubmittedOrder {
    Order order;  // as it was submitted: the engine fills its own copy
    Quantity executed{0};

    Quantity remaining() const { return order.getInitialQuantity() - executed; }
};

struct Coverage {
    std::size_t limitBuys{0};
    std::size_t limitSells{0};
    std::size_t marketBuys{0};
    std::size_t marketSells{0};
    std::size_t gtcLimits{0};
    std::size_t fakLimits{0};
    std::size_t successfulCancels{0};
    std::size_t refusedCancels{0};
    std::size_t restingPartialFills{0};   // a resting order was filled, but not completely
    std::size_t fakRemaindersDropped{0};  // a FAK limit order traded, but not completely
    std::size_t stepsWithBothSides{0};
    std::size_t largestBook{0};
    std::size_t totalBookSize{0};  // summed over all steps, to calculate the average
};

struct TestState {
    OrderBook book;
    std::vector<SubmittedOrder> submitted;  // the order with id N is at index N - 1
    std::vector<OrderId> liveIds;           // sorted, because new ids only go up
    Trades allTrades;                       // everything addOrder has returned
    Coverage coverage;
};

bool wasSubmitted(const TestState& state, OrderId id) {
    return id >= 1 && id <= state.submitted.size();
}

SubmittedOrder& findSubmitted(TestState& state, OrderId id) {
    REQUIRE(wasSubmitted(state, id));
    return state.submitted[static_cast<std::size_t>(id - 1)];
}

bool isLive(const TestState& state, OrderId id) {
    return std::binary_search(state.liveIds.begin(), state.liveIds.end(), id);
}

OrderId randomCancelId(Random& random, const TestState& state) {
    if (!state.liveIds.empty() && randomChance(random, cancelLivePercent)) {
        return state.liveIds[randomBetween(random, 0, state.liveIds.size() - 1)];
    }

    const OrderId newestId = state.submitted.size();
    if (newestId > 0 && randomChance(random, 50)) {
        return randomBetween(random, 1, newestId);  // nearly always filled or cancelled already
    }
    return newestId + randomBetween(random, 1, 1000);  // not submitted yet
}

Price randomLimitPrice(Random& random, Side side) {
    const bool isBuy = side == Side::Buy;
    const Price lowest = isBuy ? lowestBuyPrice : lowestSellPrice;
    const Price highest = isBuy ? highestBuyPrice : highestSellPrice;
    return static_cast<Price>(randomBetween(random,
                                            static_cast<std::uint64_t>(lowest),
                                            static_cast<std::uint64_t>(highest)));
}

Quantity randomQuantity(Random& random, Quantity largest) {
    return static_cast<Quantity>(randomBetween(random, 1, largest));
}

// Each random number is drawn in its own statement. As arguments of one call,
// the compiler could draw them in any order.
Operation randomOperation(Random& random, const TestState& state) {
    Operation operation;
    operation.action = randomAction(random);

    if (operation.action == Action::Cancel) {
        operation.id = randomCancelId(random, state);
        return operation;
    }

    operation.id = state.submitted.size() + 1;
    if (isLimit(operation.action)) {
        operation.quantity = randomQuantity(random, largestLimitQuantity);
        operation.price = randomLimitPrice(random, sideOf(operation.action));
        operation.timeInForce =
            randomChance(random, gtcPercent) ? TimeInForce::GTC : TimeInForce::FAK;
    } else {
        operation.quantity = randomQuantity(random, largestMarketQuantity);
    }
    return operation;
}

// --------------------------------------------------
// Checks on the result of one operation
// --------------------------------------------------

bool isSameTrade(const Trade& a, const Trade& b) {
    return a.buyOrderId == b.buyOrderId && a.sellOrderId == b.sellOrderId &&
           a.price == b.price && a.quantity == b.quantity;
}

void checkPriceIsWithinLimit(const Order& order, Price tradePrice) {
    if (!order.getPrice()) {
        return;  // a market order accepts any price
    }
    if (order.getSide() == Side::Buy) {
        REQUIRE(tradePrice <= *order.getPrice());
    } else {
        REQUIRE(tradePrice >= *order.getPrice());
    }
}

// Called for the buyer and for the seller of every trade.
void checkAndRecordExecution(TestState& state, OrderId id, Side side, const Trade& trade) {
    SubmittedOrder& submitted = findSubmitted(state, id);
    REQUIRE(submitted.order.getSide() == side);
    REQUIRE(trade.quantity > 0);
    REQUIRE(trade.quantity <= submitted.remaining());  // never more than was submitted
    checkPriceIsWithinLimit(submitted.order, trade.price);

    submitted.executed += trade.quantity;
    if (submitted.remaining() == 0) {
        std::erase(state.liveIds, id);
    }
}

// Compares only the new trades. Comparing the whole history after every operation
// would make the test slower and slower as the history grows.
void checkNewTradesAreInHistory(const TestState& state, const Trades& newTrades) {
    const Trades& history = state.book.getTradeHistory().getTrades();
    const std::size_t oldCount = state.allTrades.size();

    REQUIRE(history.size() == oldCount + newTrades.size());
    REQUIRE(state.book.getTradeHistory().getTradeCount() == history.size());
    for (std::size_t i = 0; i < newTrades.size(); ++i) {
        REQUIRE(isSameTrade(history[oldCount + i], newTrades[i]));
    }
}

void checkWholeHistory(const TestState& state) {
    const Trades& history = state.book.getTradeHistory().getTrades();
    REQUIRE(std::equal(history.begin(), history.end(),
                       state.allTrades.begin(), state.allTrades.end(), isSameTrade));
}

// --------------------------------------------------
// Checks on the whole book
// --------------------------------------------------

void checkBookIsNotCrossed(const OrderBook& book) {
    const auto bestBid = book.getBestBid();
    const auto bestAsk = book.getBestAsk();
    if (bestBid && bestAsk) {
        REQUIRE(*bestBid < *bestAsk);
    }
}

// This also finds an empty price level that was left behind: the best price would
// then come from a level without orders. For an empty side both are std::nullopt.
void checkBestPricesMatchSnapshot(const OrderBook& book, const OrderBookSnapshot& snapshot) {
    const auto firstBid = snapshot.bids.empty() ? std::nullopt : snapshot.bids.front().getPrice();
    const auto firstAsk = snapshot.asks.empty() ? std::nullopt : snapshot.asks.front().getPrice();
    REQUIRE(book.getBestBid() == firstBid);
    REQUIRE(book.getBestAsk() == firstAsk);
}

void checkSnapshotIsSorted(const OrderBookSnapshot& snapshot) {
    const auto higherPrice = [](const Order& a, const Order& b) {
        return a.getPrice() > b.getPrice();
    };
    const auto lowerPrice = [](const Order& a, const Order& b) {
        return a.getPrice() < b.getPrice();
    };
    REQUIRE(std::is_sorted(snapshot.bids.begin(), snapshot.bids.end(), higherPrice));
    REQUIRE(std::is_sorted(snapshot.asks.begin(), snapshot.asks.end(), lowerPrice));
}

void checkOnlyOpenGtcLimitOrdersRest(const std::vector<Order>& orders, Side side) {
    for (const Order& order : orders) {
        REQUIRE(order.getSide() == side);
        REQUIRE(order.getRemainingQuantity() > 0);
        REQUIRE(order.getOrderType() != OrderType::Market);
        REQUIRE(order.getTimeInForce() != TimeInForce::FAK);
    }
}

void checkOrdersAreIndexed(const OrderBook& book, const std::vector<Order>& orders) {
    for (const Order& order : orders) {
        REQUIRE(book.containsOrder(order.getOrderId()));
    }
}

void checkRemainingQuantities(TestState& state, const std::vector<Order>& orders) {
    for (const Order& order : orders) {
        const SubmittedOrder& submitted = findSubmitted(state, order.getOrderId());
        REQUIRE(order.getRemainingQuantity() == submitted.remaining());
    }
}

void checkRestingIds(const TestState& state, const OrderBookSnapshot& snapshot) {
    std::vector<OrderId> ids;
    ids.reserve(snapshot.bids.size() + snapshot.asks.size());
    for (const Order& order : snapshot.bids) ids.push_back(order.getOrderId());
    for (const Order& order : snapshot.asks) ids.push_back(order.getOrderId());
    REQUIRE(ids.size() == state.book.getOrderCount());

    // After sorting, equal ids are next to each other.
    std::sort(ids.begin(), ids.end());
    REQUIRE(std::adjacent_find(ids.begin(), ids.end()) == ids.end());

    // Exactly the orders that should still be open: none missing, none extra.
    REQUIRE(ids == state.liveIds);
}

void checkWholeBook(TestState& state) {
    const OrderBookSnapshot snapshot = state.book.getSnapshot();

    checkBookIsNotCrossed(state.book);
    checkBestPricesMatchSnapshot(state.book, snapshot);
    checkSnapshotIsSorted(snapshot);
    checkOnlyOpenGtcLimitOrdersRest(snapshot.bids, Side::Buy);
    checkOnlyOpenGtcLimitOrdersRest(snapshot.asks, Side::Sell);
    checkOrdersAreIndexed(state.book, snapshot.bids);
    checkOrdersAreIndexed(state.book, snapshot.asks);
    checkRestingIds(state, snapshot);
    checkRemainingQuantities(state, snapshot.bids);
    checkRemainingQuantities(state, snapshot.asks);

    const std::size_t bookSize = snapshot.bids.size() + snapshot.asks.size();
    state.coverage.totalBookSize += bookSize;
    state.coverage.largestBook = std::max(state.coverage.largestBook, bookSize);
    if (!snapshot.bids.empty() && !snapshot.asks.empty()) {
        ++state.coverage.stepsWithBothSides;
    }
}

// --------------------------------------------------
// Running the operations
// --------------------------------------------------

void countSubmittedOrder(Coverage& coverage, const Operation& operation) {
    switch (operation.action) {
        case Action::LimitBuy:   ++coverage.limitBuys; break;
        case Action::LimitSell:  ++coverage.limitSells; break;
        case Action::MarketBuy:  ++coverage.marketBuys; break;
        case Action::MarketSell: ++coverage.marketSells; break;
        case Action::Cancel:     break;
    }
    if (isLimit(operation.action)) {
        const bool isGtc = operation.timeInForce == TimeInForce::GTC;
        ++(isGtc ? coverage.gtcLimits : coverage.fakLimits);
    }
}

void runCancel(TestState& state, OrderId id) {
    const bool shouldSucceed = isLive(state, id);
    REQUIRE(state.book.cancelOrder(id) == shouldSucceed);
    REQUIRE(!state.book.containsOrder(id));

    if (shouldSucceed) {
        std::erase(state.liveIds, id);
        ++state.coverage.successfulCancels;
    } else {
        ++state.coverage.refusedCancels;
    }
    checkNewTradesAreInHistory(state, {});  // a cancel must not add trades
}

void runNewOrder(TestState& state, const Operation& operation) {
    const Order order = makeOrder(operation);
    state.submitted.push_back(SubmittedOrder{.order = order});
    countSubmittedOrder(state.coverage, operation);

    const Trades trades = state.book.addOrder(order);

    for (const Trade& trade : trades) {
        const bool isBuy = order.getSide() == Side::Buy;
        const OrderId incomingId = isBuy ? trade.buyOrderId : trade.sellOrderId;
        const OrderId restingId = isBuy ? trade.sellOrderId : trade.buyOrderId;
        REQUIRE(incomingId == operation.id);

        checkAndRecordExecution(state, trade.buyOrderId, Side::Buy, trade);
        checkAndRecordExecution(state, trade.sellOrderId, Side::Sell, trade);
        if (findSubmitted(state, restingId).remaining() > 0) {
            ++state.coverage.restingPartialFills;
        }
    }

    checkNewTradesAreInHistory(state, trades);
    state.allTrades.insert(state.allTrades.end(), trades.begin(), trades.end());

    const bool hasRemainder = findSubmitted(state, operation.id).remaining() > 0;
    if (hasRemainder && operation.timeInForce == TimeInForce::GTC) {
        state.liveIds.push_back(operation.id);
    }
    if (hasRemainder && !trades.empty() && isLimit(operation.action) &&
        operation.timeInForce == TimeInForce::FAK) {
        ++state.coverage.fakRemaindersDropped;
    }
}

void runOperation(TestState& state, const Operation& operation) {
    if (operation.action == Action::Cancel) {
        runCancel(state, operation.id);
    } else {
        runNewOrder(state, operation);
    }
}

void printCoverage(const TestState& state) {
    const Coverage& coverage = state.coverage;
    std::cout << "seed " << seed << ", " << operationCount << " operations\n"
              << "limit orders:   " << coverage.limitBuys << " buys, "
              << coverage.limitSells << " sells ("
              << coverage.gtcLimits << " GTC, " << coverage.fakLimits << " FAK)\n"
              << "market orders:  " << coverage.marketBuys << " buys, "
              << coverage.marketSells << " sells\n"
              << "cancels:        " << coverage.successfulCancels << " successful, "
              << coverage.refusedCancels << " refused\n"
              << "trades:         " << state.allTrades.size() << "\n"
              << "partial fills:  " << coverage.restingPartialFills << " resting orders, "
              << coverage.fakRemaindersDropped << " FAK limit orders\n"
              << "resting orders: " << coverage.totalBookSize / operationCount << " on average, "
              << coverage.largestBook << " at most, "
              << state.liveIds.size() << " at the end\n"
              << "both sides had orders after " << coverage.stepsWithBothSides
              << " operations\n";
}

// Without this, a mistake in the test (for example a book that is always empty)
// could make every check above pass without testing anything.
void checkCoverage(const TestState& state) {
    constexpr std::size_t enough = 100;
    CHECK(state.allTrades.size() >= enough);
    CHECK(state.coverage.restingPartialFills >= enough);
    CHECK(state.coverage.fakRemaindersDropped >= enough);
    CHECK(state.coverage.successfulCancels >= enough);
    CHECK(state.coverage.refusedCancels >= enough);
    CHECK(state.coverage.stepsWithBothSides >= enough);
}

void random_operations_keep_the_book_valid() {
    Random random{seed};
    TestState state;

    for (std::size_t number = 1; number <= operationCount; ++number) {
        const Operation operation = randomOperation(random, state);
        try {
            runOperation(state, operation);
            checkWholeBook(state);
        } catch (...) {
            // Both a failed REQUIRE and an exception from the engine arrive here.
            std::cerr << "    seed " << seed << ", operation " << number << ": ";
            printOperation(operation);
            std::cerr << "\n";
            throw;  // stop the run: RUN_TEST reports the failure
        }
    }

    checkWholeHistory(state);
    printCoverage(state);
    checkCoverage(state);
}

}  // namespace

int main() {
    RUN_TEST(random_operations_keep_the_book_valid);
    return test::finish();
}
