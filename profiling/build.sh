#!/bin/bash
# Builds the profiling workloads in build/profiling: the flags of the benchmarks
# (-O3 -DNDEBUG) plus -g, which adds debug symbols.
set -euo pipefail
cd "$(dirname "$0")/.."

cmake -S . -B build/profiling \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -g" \
    -DTRADEFLOW_BUILD_PROFILING=ON
cmake --build build/profiling --parallel
