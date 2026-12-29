#!/bin/bash
# Runs the experiments and saves them in profiling/results/<date>_<time>_<commit>/.
# Build first with profiling/build.sh.
#
#   ./profiling/run_experiments.sh                    everything, three times
#   ./profiling/run_experiments.sh cancel history     only these
#   ROUNDS=1 ./profiling/run_experiments.sh snapshot  only once
#
# Experiments: cancel steps latency layout snapshot history counters
# `counters` needs Xcode and always runs once.
set -euo pipefail
cd "$(dirname "$0")/.."

programs=build/profiling/profiling
rounds=${ROUNDS:-3}
experiments=${*:-cancel steps latency layout snapshot history counters}
output="profiling/results/$(date +%Y-%m-%d_%H%M)_$(git describe --always)"
mkdir -p "${output}"
caffeinate -i -w $$ &  # no idle sleep until this script ends

run_once() {
    case $1 in
        cancel)
            for orders in 100000 200000 300000 500000 750000 1000000; do
                "${programs}/cancel_profile" "${orders}" 1000 3 2>/dev/null
            done ;;
        steps)
            for orders in 100000 200000 300000 500000 750000 1000000; do
                "${programs}/cancel_steps" "${orders}" 1000
            done
            "${programs}/cancel_steps" 100000 25000 ;;  # many levels become empty
        latency)
            "${programs}/memory_latency" ;;
        snapshot)
            for pattern in random round-robin level-by-level; do
                for levels in 50 250 1000 5000 25000; do
                    "${programs}/snapshot_profile" 100000 "${levels}" "${pattern}"
                done
                "${programs}/snapshot_profile" 1000000 1000 "${pattern}"
            done ;;
        history)
            "${programs}/history_profile" normal
            "${programs}/history_profile" touched ;;
        *)
            echo "unknown experiment: $1" >&2; exit 1 ;;
    esac
}

print_layouts() {
    "${programs}/memory_layout"
    for orders in 100000 200000 300000 500000 750000 1000000; do
        echo
        "${programs}/memory_layout" "${orders}" 1000
    done
}

# record_counters <operations per region> <counters> <workload> [arguments]
record_counters() {
    local operations=$1; shift
    local trace="profiling/traces/$(IFS=_; echo "$*").trace"
    ./profiling/record_trace.sh "$@" >/dev/null 2>&1
    printf '{"experiment": "counters: %s", "workload": "%s", "values": %s}\n' "$1" "${*:2}" \
        "$(python3 profiling/trace_counters.py "${trace}" "${operations}")"
    rm -rf "${trace}"  # hundreds of megabytes
}

run_counters() {
    for counters in processing data_address_translation_metrics l1d_miss_sampling; do
        record_counters 100000 "${counters}" check
        for orders in 100000 200000 300000 500000 750000 1000000; do
            record_counters 20000 "${counters}" cancel "${orders}"
        done
    done
    for pattern in random round-robin level-by-level; do
        for counters in processing l1d_miss_sampling; do
            record_counters 100000 "${counters}" snapshot 100000 1000 "${pattern}"
        done
    done
}

for round in $(seq "${rounds}"); do
    for experiment in ${experiments}; do
        case ${experiment} in
            layout|counters) [[ ${round} == 1 ]] || continue ;;  # once is enough
        esac
        echo "round ${round}: ${experiment}"
        case ${experiment} in
            layout) print_layouts >"${output}/layout.txt"; continue ;;
            counters) run_counters >"${output}/counters.jsonl"; continue ;;
        esac
        run_once "${experiment}" >>"${output}/${experiment}.jsonl"
    done
done
echo "Saved ${output}"
