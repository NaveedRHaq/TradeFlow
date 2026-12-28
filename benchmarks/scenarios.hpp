#pragma once

#include "book_layout.hpp"
#include "operations.hpp"

#include "tradeflow/order.hpp"
#include "tradeflow/order_book.hpp"
#include "tradeflow/types.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

// A scenario owns a book and prepares the workload for it. Nothing in this file is
// ever timed. The benchmarks repeat three steps:
//
//   nextBatch()    prepare operations
//   (execute them, timed)
//   restoreBook()  bring the book back to its normal depth

namespace bench {

class Scenario {
public:
    explicit Scenario(BookShape shape) : shape_{shape} {}
    virtual ~Scenario() = default;

    Scenario(const Scenario&) = delete;
    Scenario& operator=(const Scenario&) = delete;

    // Replaces the book, and with it the trade history, by a new one.
    virtual void buildBook() = 0;
    virtual std::size_t batchSize() const { return batchSizeFor(depth()); }
    virtual std::vector<Operation> nextBatch() = 0;
    virtual void restoreBook(const std::vector<Operation>& operations,
                             const std::vector<OperationResult>& results) = 0;

    std::size_t depth() const { return shape_.orders; }
    std::size_t levels() const { return shape_.levelsPerSide; }
    tradeflow::OrderBook& book() { return book_; }

protected:
    struct Levels {
        std::size_t first;
        std::size_t count;
    };
    struct Quantities {
        tradeflow::Quantity smallest;
        tradeflow::Quantity largest;
    };

    void clearBook() { book_ = tradeflow::OrderBook{}; }

    // A GTC limit order with the next id.
    tradeflow::Order makeOrder(tradeflow::Side side, tradeflow::Price price,
                               tradeflow::Quantity quantity);
    void addResting(const tradeflow::Order& order);

    // Adds orders to both sides, at least one in every level, and returns them.
    std::vector<tradeflow::Order> addRestingOrders(std::size_t count, Levels levels,
                                                   Quantities quantities);

    // Replaces random orders by equal ones, three times as many as there are.
    //
    // In a new book, orders with neighbouring ids are also neighbours in memory.
    // Cancels scatter them. Without this step, a cancel in a large book becomes
    // slower during the measurement, and the result depends on how long it runs.
    void ageBook(std::vector<tradeflow::Order>& orders);

    // An order with a new id and the side, price and quantity of an old one.
    tradeflow::Order makeEqualOrder(const tradeflow::Order& old);

    // Puts back an equal order for each order that was filled.
    void replaceFilledOrders(const std::vector<Operation>& operations,
                             const std::vector<OperationResult>& results);

    Random random_{seed};

private:
    BookShape shape_;
    tradeflow::OrderBook book_;
    std::uint64_t nextOrderNumber_{1};
};

// Orders that do not cross. 10% of them create a new price level.
class InsertScenario : public Scenario {
public:
    using Scenario::Scenario;
    void buildBook() override;
    std::vector<Operation> nextBatch() override;
    void restoreBook(const std::vector<Operation>& operations,
                     const std::vector<OperationResult>& results) override;
};

// Cancels of random live orders.
class CancelScenario : public Scenario {
public:
    using Scenario::Scenario;
    void buildBook() override;
    std::vector<Operation> nextBatch() override;
    void restoreBook(const std::vector<Operation>& operations,
                     const std::vector<OperationResult>& results) override;

private:
    std::vector<tradeflow::Order> live_;
};

// Each order completely fills the oldest order at the best price.
class SingleFillScenario : public Scenario {
public:
    using Scenario::Scenario;
    void buildBook() override;
    std::vector<Operation> nextBatch() override;
    void restoreBook(const std::vector<Operation>& operations,
                     const std::vector<OperationResult>& results) override;

private:
    std::size_t nextSide_{0};
};

// Each order fills 10 orders and empties the 5 best price levels. For this, the
// best levels of the book are thin: 2 orders each.
class SweepScenario : public Scenario {
public:
    using Scenario::Scenario;
    void buildBook() override;
    std::size_t batchSize() const override;
    std::vector<Operation> nextBatch() override;
    void restoreBook(const std::vector<Operation>& operations,
                     const std::vector<OperationResult>& results) override;

private:
    std::size_t thinLevelsPerSide() const;

    std::size_t nextSide_{0};
};

// Each order is smaller than the oldest order at the best price, which stays in the
// book with a smaller quantity.
class PartialRestingFillScenario : public Scenario {
public:
    using Scenario::Scenario;
    void buildBook() override;
    std::vector<Operation> nextBatch() override;
    void restoreBook(const std::vector<Operation>& operations,
                     const std::vector<OperationResult>& results) override;

private:
    std::size_t nextSide_{0};
};

// Each order is twice as large as the only order it can match. The first half is
// filled, and the other half rests at the same price as the new best order. The next
// order comes from the other side and does the same with that remainder.
class PartialIncomingFillScenario : public Scenario {
public:
    using Scenario::Scenario;
    void buildBook() override;
    std::vector<Operation> nextBatch() override;
    void restoreBook(const std::vector<Operation>& operations,
                     const std::vector<OperationResult>& results) override;

private:
    std::size_t nextSide_{0};
};

// 50% inserts, 40% cancels and 10% matching orders, in random order.
//
// The best level of each side is reserved for matching: matching orders take
// orders from it and one fifth of the inserts refill it. Cancels only choose from
// the other levels. This way every cancel is known to succeed when it is prepared,
// without a copy of the matching logic here, and the depth stays constant.
class MixedScenario : public Scenario {
public:
    using Scenario::Scenario;
    void buildBook() override;
    std::vector<Operation> nextBatch() override;
    void restoreBook(const std::vector<Operation>& operations,
                     const std::vector<OperationResult>& results) override;

private:
    enum class Step { DeepInsert, BestLevelInsert, Cancel, Match };

    Operation prepare(Step step);
    Operation prepareDeepInsert();

    std::vector<tradeflow::Order> deepOrders_;
    std::size_t nextInsertSide_{0};
    std::size_t nextMatchSide_{0};
};

}  // namespace bench
