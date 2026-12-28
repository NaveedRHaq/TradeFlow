#include "scenarios.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace bench {

using tradeflow::Order;
using tradeflow::OrderType;
using tradeflow::Price;
using tradeflow::Quantity;
using tradeflow::Side;
using tradeflow::TimeInForce;
using tradeflow::Trade;

namespace {

constexpr std::array<Side, 2> sides{Side::Buy, Side::Sell};

// Orders that will be matched all have this size, so the number of fills of a
// matching order is known in advance.
constexpr Quantity lot = 10;

constexpr std::size_t levelsPerSweep = 5;
constexpr std::size_t ordersPerThinLevel = 2;
constexpr std::size_t fillsPerSweep = levelsPerSweep * ordersPerThinLevel;

Side opposite(Side side) {
    return side == Side::Buy ? Side::Sell : Side::Buy;
}

Side alternate(std::size_t& counter) {
    return sides[counter++ % 2];
}

Side randomSide(Random& random) {
    return sides[static_cast<std::size_t>(randomBetween(random, 0, 1))];
}

Quantity randomQuantity(Random& random, Quantity smallest, Quantity largest) {
    return static_cast<Quantity>(randomBetween(random, smallest, largest));
}

// A limit that crosses every level on the other side.
Price crossingPrice(Side side) {
    return side == Side::Buy ? 200'000 : 1;
}

// std::shuffle may give a different order with another standard library.
template <typename T>
void shuffle(Random& random, std::vector<T>& values) {
    for (std::size_t i = values.size(); i > 1; --i) {
        const auto other = static_cast<std::size_t>(randomBetween(random, 0, i - 1));
        std::swap(values[i - 1], values[other]);
    }
}

Order takeRandom(Random& random, std::vector<Order>& orders) {
    const auto index = static_cast<std::size_t>(randomBetween(random, 0, orders.size() - 1));
    std::swap(orders[index], orders.back());
    const Order taken = orders.back();
    orders.pop_back();
    return taken;
}

struct NewLevel {
    Side side;
    std::size_t level;
};

std::vector<NewLevel> shuffledNewLevels(Random& random, std::size_t count) {
    std::vector<NewLevel> levels;
    levels.reserve(2 * count);
    for (std::size_t level = 0; level < count; ++level) {
        levels.push_back({Side::Buy, level});
        levels.push_back({Side::Sell, level});
    }
    shuffle(random, levels);
    return levels;
}

}  // namespace

// --------------------------------------------------
// Shared by all scenarios
// --------------------------------------------------

Order Scenario::makeOrder(Side side, Price price, Quantity quantity) {
    return Order{OrderType::Limit, TimeInForce::GTC, nextId_++, side, price, quantity};
}

void Scenario::addResting(const Order& order) {
    require(book_.addOrder(order).empty(), "an order that should rest has traded");
}

std::vector<Order> Scenario::addRestingOrders(std::size_t count, Levels levels,
                                              Quantities quantities) {
    std::vector<Order> added;
    added.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const Side side = sides[i % 2];
        const std::size_t indexOnSide = i / 2;
        const std::size_t level =
            indexOnSide < levels.count ? indexOnSide : randomLevel(random_, levels.count);
        const Quantity quantity =
            randomQuantity(random_, quantities.smallest, quantities.largest);

        added.push_back(makeOrder(side, regularPrice(side, levels.first + level), quantity));
        addResting(added.back());
    }
    return added;
}

Order Scenario::makeEqualOrder(const Order& old) {
    return makeOrder(old.getSide(), old.getPrice().value(), old.getInitialQuantity());
}

void Scenario::ageBook(std::vector<Order>& orders) {
    for (std::size_t i = 0; i < 3 * orders.size(); ++i) {
        Order& order = orders[static_cast<std::size_t>(
            randomBetween(random_, 0, orders.size() - 1))];
        require(book_.cancelOrder(order.getOrderId()), "an order to replace was not found");
        order = makeEqualOrder(order);
        addResting(order);
    }
}

void Scenario::replaceFilledOrders(const std::vector<Operation>& operations,
                                   const std::vector<OperationResult>& results) {
    for (std::size_t i = 0; i < operations.size(); ++i) {
        const Side restingSide = opposite(operations[i].order.getSide());
        for (const Trade& trade : results[i].trades) {
            addResting(makeOrder(restingSide, trade.price, trade.quantity));
        }
    }
}

// --------------------------------------------------
// Insertion
// --------------------------------------------------

void InsertScenario::buildBook() {
    clearBook();
    addRestingOrders(depth(), {0, levelsPerSide(depth())}, {1, 100});
}

std::vector<Operation> InsertScenario::nextBatch() {
    const std::size_t levels = levelsPerSide(depth());
    const std::size_t newLevelCount = batchSize() / 10;
    const std::vector<NewLevel> newLevels = shuffledNewLevels(random_, levels);

    std::vector<Operation> operations;
    operations.reserve(batchSize());
    for (std::size_t i = 0; i < batchSize(); ++i) {
        const Quantity quantity = randomQuantity(random_, 1, 100);
        if (i < newLevelCount) {
            const auto [side, level] = newLevels[i];
            const Price price = priceBetweenLevels(side, level);
            operations.push_back({Action::Insert, makeOrder(side, price, quantity)});
        } else {
            const Side side = randomSide(random_);
            const Price price = regularPrice(side, randomLevel(random_, levels));
            operations.push_back({Action::Insert, makeOrder(side, price, quantity)});
        }
    }
    shuffle(random_, operations);
    return operations;
}

void InsertScenario::restoreBook(const std::vector<Operation>& operations,
                                 const std::vector<OperationResult>&) {
    for (const Operation& operation : operations) {
        require(book().cancelOrder(operation.order.getOrderId()),
                "an inserted order is not in the book");
    }
}

// --------------------------------------------------
// Cancellation
// --------------------------------------------------

void CancelScenario::buildBook() {
    clearBook();
    live_ = addRestingOrders(depth(), {0, levelsPerSide(depth())}, {1, 100});
    ageBook(live_);
}

std::vector<Operation> CancelScenario::nextBatch() {
    std::vector<Operation> operations;
    operations.reserve(batchSize());
    for (std::size_t i = 0; i < batchSize(); ++i) {
        operations.push_back({Action::Cancel, takeRandom(random_, live_)});
    }
    return operations;
}

void CancelScenario::restoreBook(const std::vector<Operation>& operations,
                                 const std::vector<OperationResult>&) {
    for (const Operation& operation : operations) {
        live_.push_back(makeEqualOrder(operation.order));
        addResting(live_.back());
    }
}

// --------------------------------------------------
// Matching: one fill
// --------------------------------------------------

void SingleFillScenario::buildBook() {
    clearBook();
    addRestingOrders(depth(), {0, levelsPerSide(depth())}, {lot, lot});
}

std::vector<Operation> SingleFillScenario::nextBatch() {
    std::vector<Operation> operations;
    operations.reserve(batchSize());
    for (std::size_t i = 0; i < batchSize(); ++i) {
        const Side side = alternate(nextSide_);
        operations.push_back({Action::Match, makeOrder(side, crossingPrice(side), lot), 1});
    }
    return operations;
}

void SingleFillScenario::restoreBook(const std::vector<Operation>& operations,
                                     const std::vector<OperationResult>& results) {
    replaceFilledOrders(operations, results);
}

// --------------------------------------------------
// Matching: sweep
// --------------------------------------------------

std::size_t SweepScenario::batchSize() const {
    return std::clamp<std::size_t>(depth() / 100, 1, 10);
}

std::size_t SweepScenario::thinLevelsPerSide() const {
    const std::size_t sweepsPerSide = (batchSize() + 1) / 2;
    return sweepsPerSide * levelsPerSweep;
}

void SweepScenario::buildBook() {
    clearBook();
    const std::size_t thinLevels = thinLevelsPerSide();
    for (std::size_t level = 0; level < thinLevels; ++level) {
        for (std::size_t i = 0; i < ordersPerThinLevel; ++i) {
            for (const Side side : sides) {
                addResting(makeOrder(side, regularPrice(side, level), lot));
            }
        }
    }
    addRestingOrders(depth() - book().getOrderCount(), {thinLevels, levelsPerSide(depth())},
                     {lot, lot});
}

std::vector<Operation> SweepScenario::nextBatch() {
    std::vector<Operation> operations;
    operations.reserve(batchSize());
    for (std::size_t i = 0; i < batchSize(); ++i) {
        const Side side = alternate(nextSide_);
        const Quantity quantity = lot * static_cast<Quantity>(fillsPerSweep);
        operations.push_back(
            {Action::Match, makeOrder(side, crossingPrice(side), quantity), fillsPerSweep});
    }
    return operations;
}

void SweepScenario::restoreBook(const std::vector<Operation>& operations,
                                const std::vector<OperationResult>& results) {
    replaceFilledOrders(operations, results);
}

// --------------------------------------------------
// Mixed
// --------------------------------------------------

void MixedScenario::buildBook() {
    clearBook();
    // Enough for a batch in which every match comes before every refill.
    const std::size_t bestLevelOrders = 2 * std::max<std::size_t>(5, batchSize() / 10);
    addRestingOrders(bestLevelOrders, {0, 1}, {lot, lot});
    deepOrders_ = addRestingOrders(depth() - bestLevelOrders, {1, levelsPerSide(depth())},
                                   {1, 100});
    ageBook(deepOrders_);
}

std::vector<Operation> MixedScenario::nextBatch() {
    constexpr std::array<Step, 10> ratio{
        Step::DeepInsert, Step::DeepInsert, Step::DeepInsert, Step::DeepInsert,
        Step::BestLevelInsert,
        Step::Cancel, Step::Cancel, Step::Cancel, Step::Cancel,
        Step::Match};

    std::vector<Step> steps;
    steps.reserve(batchSize());
    for (std::size_t i = 0; i < batchSize(); ++i) {
        steps.push_back(ratio[i % ratio.size()]);
    }
    shuffle(random_, steps);

    std::vector<Operation> operations;
    operations.reserve(steps.size());
    for (const Step step : steps) {
        operations.push_back(prepare(step));
    }
    return operations;
}

Operation MixedScenario::prepare(Step step) {
    switch (step) {
        case Step::DeepInsert:
            return prepareDeepInsert();
        case Step::Cancel:
            return {Action::Cancel, takeRandom(random_, deepOrders_)};
        case Step::BestLevelInsert: {
            // Matches alternate between buys and sells. So do the refills, but on the
            // other side: a buy order takes a resting sell order.
            const Side side = opposite(alternate(nextInsertSide_));
            return {Action::Insert, makeOrder(side, regularPrice(side, 0), lot)};
        }
        case Step::Match:
            break;
    }
    const Side side = alternate(nextMatchSide_);
    return {Action::Match, makeOrder(side, regularPrice(opposite(side), 0), lot), 1};
}

Operation MixedScenario::prepareDeepInsert() {
    const Side side = randomSide(random_);
    const std::size_t level = 1 + randomLevel(random_, levelsPerSide(depth()));
    const Quantity quantity = randomQuantity(random_, 1, 100);
    deepOrders_.push_back(makeOrder(side, regularPrice(side, level), quantity));
    return {Action::Insert, deepOrders_.back()};
}

// Nothing to do: every batch adds as many orders as it removes.
void MixedScenario::restoreBook(const std::vector<Operation>&,
                                const std::vector<OperationResult>&) {}

}  // namespace bench
