#!/usr/bin/env python3
"""Prints the main numbers of one or more result files next to each other.

    python3 benchmarks/summarize.py benchmarks/results/*.json

For throughput, "spread" is the difference between the fastest and the slowest file.
A change in the engine that is not clearly larger than the spread proves nothing.
"""
import json
import sys


def read(path):
    """Returns {name: result}, with the median of the repeated benchmarks."""
    results = {}
    for result in json.load(open(path))["benchmarks"]:
        repeated = result["repetitions"] > 1
        if not repeated or result.get("aggregate_name") == "median":
            name = result["run_name"].split("/iterations:")[0].removesuffix("/manual_time")
            results[name] = result
    return results


def number(value):
    return f"{value:,.1f}" if value < 1_000 else f"{value:,.0f}"


files = [read(path) for path in sys.argv[1:]]
if not files:
    sys.exit(__doc__)

for name in files[0]:
    results = [file[name] for file in files if name in file]
    if "ns_per_op" in results[0]:
        times = [result["ns_per_op"] for result in results]
        text = "ns per operation: " + "  ".join(number(time) for time in times)
        if len(times) > 1:
            text += f"  spread {100 * (max(times) / min(times) - 1):.1f}%"
    elif "bytes_per_order" in results[0]:
        text = "bytes per order: " + "  ".join(number(r["bytes_per_order"]) for r in results)
    else:
        keys = ("p50_ns", "p95_ns", "p99_ns", "p999_ns")
        text = "p50/p95/p99/p99.9 ns: " + "  ".join(
            "/".join(number(r[key]) if key in r else "-" for key in keys) for r in results)
    print(f"{name:40} {text}")
