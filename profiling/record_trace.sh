#!/bin/bash
# Records one workload with Instruments. Needs Xcode, not only the Command Line Tools.
#
#   ./profiling/record_trace.sh time        cancel 1000000
#   ./profiling/record_trace.sh time        snapshot 100000 1000 random
#   ./profiling/record_trace.sh allocations history
#   ./profiling/record_trace.sh processing  cancel 1000000
#
# The first argument is `time`, `allocations`, or a set of hardware counters from
# counter_options.py: bottlenecks, processing, l1d_miss_sampling,
# data_address_translation_metrics, l1d_metrics.
#
# Open the result with: open profiling/traces/<name>.trace
set -euo pipefail
cd "$(dirname "$0")/.."

# Uses Xcode without changing the setting of xcode-select, which would need sudo.
export DEVELOPER_DIR=${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}
if ! xcrun --find xctrace >/dev/null 2>&1; then
    echo "xctrace was not found. Install Xcode, open it once, then try again." >&2
    echo "Without Xcode, use profiling/sample.sh." >&2
    exit 1
fi

kind=${1:-}
workload=${2:-}
programs=build/profiling/profiling
case ${workload} in
    cancel)
        batch=20000  # see "Hardware counters" in profiling/README.md
        [[ ${kind} == time ]] && batch=1000
        command=("${programs}/cancel_profile" "${3:-1000000}" 1000 4 "${batch}") ;;
    snapshot) command=("${programs}/snapshot_profile" "${3:-100000}" "${4:-1000}" "${5:-random}" 4) ;;
    history) command=("${programs}/history_profile" loop 4) ;;
    check) command=("${programs}/memory_latency" check) ;;
    *) echo "usage: record_trace.sh <kind> cancel|snapshot|history|check [arguments]" >&2; exit 1 ;;
esac

mkdir -p profiling/traces
output="profiling/traces/$(IFS=_; echo "$*").trace"
options=$(mktemp)
trap 'rm -f "${options}"' EXIT
rm -rf "${output}"

case ${kind} in
    time) arguments=(--template "Time Profiler") ;;
    allocations)
        if [[ ${workload} == cancel ]]; then
            echo "This would record tens of millions of allocations." >&2
            echo "Use snapshot or history, or memory_layout for the memory of the book." >&2
            exit 1
        fi
        arguments=(--template "Allocations") ;;
    *)
        python3 profiling/counter_options.py "${kind}" >"${options}"
        arguments=(--template "CPU Counters" --recording-options "${options}") ;;
esac

xcrun xctrace record "${arguments[@]}" --output "${output}" --launch -- "${command[@]}"
