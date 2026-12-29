#!/bin/bash
# Prints where the compiler puts every member of Order, OrderEntry, PriceLevel and Trade.
set -euo pipefail
cd "$(dirname "$0")/.."

echo '#include "tradeflow/order_book.hpp"
std::size_t sizes = sizeof(tradeflow::Order) + sizeof(tradeflow::OrderEntry) +
                    sizeof(tradeflow::PriceLevel) + sizeof(tradeflow::Trade);' |
    clang++ -std=c++20 -Iinclude -x c++ -Xclang -fdump-record-layouts -fsyntax-only - |
    awk 'BEGIN { RS = "" } /\| (class|struct) tradeflow::(Order|OrderEntry|PriceLevel|Trade)\n/'
