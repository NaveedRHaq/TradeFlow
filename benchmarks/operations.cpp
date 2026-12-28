#include "operations.hpp"

#include <stdexcept>

namespace bench {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void checkResult(const Operation& operation, const OperationResult& result) {
    switch (operation.action) {
        case Action::Insert:
            require(result.trades.empty(), "an insert traded");
            break;
        case Action::Cancel:
            require(result.cancelled, "a cancel did not find its order");
            break;
        case Action::Match: {
            require(result.trades.size() == operation.expectedFills,
                    "a match had an unexpected number of fills");
            tradeflow::Quantity filled = 0;
            for (const tradeflow::Trade& trade : result.trades) {
                filled += trade.quantity;
            }
            require(filled == operation.order.getInitialQuantity(),
                    "a matching order was not completely filled");
            break;
        }
    }
}

std::ptrdiff_t depthChange(const Operation& operation) {
    switch (operation.action) {
        case Action::Insert: return 1;
        case Action::Cancel: return -1;
        case Action::Match:  return -static_cast<std::ptrdiff_t>(operation.expectedFills);
    }
    return 0;
}

}  // namespace bench
