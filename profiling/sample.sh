#!/bin/bash
# Watches one workload with `sample`, the profiler that comes with macOS. No Xcode needed.
#
#   ./profiling/sample.sh cancel 1000000
#   ./profiling/sample.sh snapshot 100000 1000 random
#   ./profiling/sample.sh history
set -euo pipefail
cd "$(dirname "$0")/.."

seconds=10
programs=build/profiling/profiling
workload=${1:-}
case ${workload} in
    cancel)
        command=("${programs}/cancel_profile" "${2:-1000000}" 1000 $((seconds + 3)))
        root=profiledCancels ;;
    snapshot)
        command=("${programs}/snapshot_profile" "${2:-100000}" "${3:-1000}" "${4:-random}" $((seconds + 3)))
        root=getSnapshot ;;
    history)
        command=("${programs}/history_profile" loop $((seconds + 3)))
        root=recordTrades ;;
    *)
        echo "usage: sample.sh cancel|snapshot|history [arguments]" >&2; exit 1 ;;
esac

mkdir -p profiling/traces
name=$(IFS=_; echo "$*")
output="profiling/traces/sample_${name}.txt"
ready=$(mktemp)
trap 'rm -f "${ready}"' EXIT

"${command[@]}" >/dev/null 2>"${ready}" &
program=$!
until grep -q ready "${ready}"; do  # the book is built
    kill -0 "${program}" 2>/dev/null || { cat "${ready}"; exit 1; }
    sleep 0.1
done
sample "${program}" "${seconds}" 1 -mayDie -file "${output}" >/dev/null 2>&1
wait "${program}"
python3 profiling/sample_summary.py "${output}" "${root}"
echo "Full call tree: ${output}"
