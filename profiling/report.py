#!/usr/bin/env python3
"""Prints the results of run_experiments.sh as Markdown tables.

    python3 profiling/report.py profiling/results/<directory>

Every number is the median of the rounds. The spread is (slowest - fastest) / fastest.
"""

import collections
import json
import pathlib
import statistics
import sys

VALUES = {"ns", "cycles", "instructions", "per_1000_cancels", "ns_close", "ns_one_per_page",
          "allocations", "allocated_mb", "page_faults", "cancels", "copied_mb",
          "orders_same_page", "orders_new_page", "median_ns_same_page", "median_ns_new_page"}


def is_value(key):
    return key in VALUES or key.endswith("_us")


def main(directory):
    groups = collections.defaultdict(lambda: collections.defaultdict(list))
    for path in sorted(pathlib.Path(directory).glob("*.jsonl")):
        for line in path.read_text().splitlines():
            row = json.loads(line)
            values = row.pop("values", None)  # hardware counters
            if values:
                VALUES.update(values)
                row.update(values)
            name = row.pop("experiment")
            settings = tuple((k, v) for k, v in row.items() if not is_value(k))
            groups[name][settings].append({k: v for k, v in row.items() if is_value(k)})

    for name, rows in groups.items():
        settings, rounds = next(iter(rows.items()))
        headers = [k for k, _ in settings] + list(rounds[0]) + ["spread"]
        print(f"\n### {name}\n\n| {' | '.join(headers)} |\n|{'---|' * len(headers)}")
        for settings, rounds in rows.items():
            cells = [str(v) for _, v in settings]
            cells += [f"{statistics.median(r[k] for r in rounds):,.6g}" for k in rounds[0]]
            main_value = next((k for k in rounds[0] if k == "ns" or k.endswith("_us")), None)
            times = [r[main_value] for r in rounds] if main_value else [1]
            spread = (max(times) - min(times)) / min(times) if min(times) else 0
            print(f"| {' | '.join(cells)} | {100 * spread:.0f}% |")


if __name__ == "__main__":
    main(*sys.argv[1:])
