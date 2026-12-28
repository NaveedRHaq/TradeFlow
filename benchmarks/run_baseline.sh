#!/bin/bash
# Runs the suite and saves it as benchmarks/results/<date>_<time>_<commit>.json.
# Build first; see benchmarks/README.md.
#
#   ./benchmarks/run_baseline.sh               everything
#   ./benchmarks/run_baseline.sh '^DepthSweep' only the names that match this filter
#
# Every benchmark gets its own process. In one process, large blocks of memory that
# an earlier benchmark freed are used again, which makes later ones look faster.
set -euo pipefail
cd "$(dirname "$0")/.."

filter=${1:-.}
benchmarks=build/release-bench/benchmarks/tradeflow_benchmarks
commit=$(git describe --always --dirty)  # "-dirty": tracked files had changes
output="benchmarks/results/$(date +%Y-%m-%d_%H%M)_${commit}.json"
parts=$(mktemp -d)
trap 'rm -rf "${parts}"' EXIT

caffeinate -i -w $$ &  # no idle sleep until this script ends

number=0
for name in $("${benchmarks}" --benchmark_list_tests --benchmark_filter="${filter}"); do
    number=$((number + 1))
    echo "${name}"
    "${benchmarks}" \
        --benchmark_filter="^${name}\$" \
        --benchmark_repetitions=5 \
        --benchmark_min_time=0.5s \
        --benchmark_context=git_commit="${commit}" \
        --benchmark_out="$(printf '%s/%03d.json' "${parts}" "${number}")" \
        >/dev/null 2>"${parts}/errors.txt" || { cat "${parts}/errors.txt"; exit 1; }
done

# One file: the context of the first process and the results of all of them.
python3 - "${output}" "${parts}"/*.json <<'PYTHON'
import json, sys

output, *parts = sys.argv[1:]
runs = [json.load(open(part)) for part in parts]
context = runs[0]["context"]
context.pop("host_name", None)  # the name of the computer is private
with open(output, "w") as file:
    json.dump({"context": context,
               "benchmarks": [result for run in runs for result in run["benchmarks"]]},
              file, indent=1)
PYTHON
echo "Saved ${output}"
