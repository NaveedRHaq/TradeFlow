#pragma once

#include "tradeflow/order.hpp"
#include "tradeflow/order_book.hpp"

#include <cstddef>
#include <vector>

// One call to the engine, prepared before timing and checked after timing.

namespace bench {

enum class Action { Insert, Cancel, Match };

struct Operation {
    Action action;
    tradeflow::Order order;        // for Cancel: the order to cancel
    std::size_t expectedFills{0};  // only Match has fills
};

// The timed code stores what the engine returned here. It is checked and
// destroyed later, so destruction is never part of a measurement.
struct OperationResult {
    tradeflow::Trades trades;
    bool cancelled{false};
};

// The only code between two clock readings. It is in the header so that it can be
// inlined: a function call of our own would be measured too.
inline void execute(tradeflow::OrderBook& book, const Operation& operation,
                    OperationResult& result) {
    if (operation.action == Action::Cancel) {
        result.cancelled = book.cancelOrder(operation.order.getOrderId());
    } else {
        result.trades = book.addOrder(operation.order);
    }
}

// Throws std::runtime_error, which stops the whole run: a benchmark that does not
// do what it claims must not produce numbers.
void require(bool condition, const char* message);

void checkResult(const Operation& operation, const OperationResult& result);

// Change in the number of resting orders. Every fill of our workloads completely
// fills one resting order.
std::ptrdiff_t depthChange(const Operation& operation);

}  // namespace bench
