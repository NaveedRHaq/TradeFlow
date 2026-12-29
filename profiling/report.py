#!/usr/bin/env python3
"""Prints the results of run_experiments.sh as Markdown tables.

    python3 profiling/report.py profiling/results/<directory>

Every number is the median of the rounds. The spread of a timing metric is
(slowest - fastest) / fastest. Timing metrics are columns named ns, ending in
_ns or _us, or containing ns_. A row with no timing metric, or with only one
measurement, prints "-".
"""

import collections
import json
import pathlib
import statistics
import sys

VALUES = {"ns", "cycles", "instructions", "per_1000_cancels", "ns_close", "ns_one_per_page",
          "allocations", "allocated_mb", "page_faults", "cancels", "copied_mb",
          "orders_same_page", "orders_new_page", "median_ns_same_page", "median_ns_new_page"}


def is_timing(key):
    return key == "ns" or key.endswith("_ns") or key.endswith("_us") or "ns_" in key


# A timing metric is always a measured value, even if VALUES does not list it.
def is_value(key):
    return key in VALUES or is_timing(key)


def spread_text(rounds, key):
    if len(rounds) < 2:
        return "-"  # one measurement cannot show consistency
    times = [r[key] for r in rounds]
    fastest = min(times)
    slowest = max(times)
    if fastest == 0:
        return "0%" if slowest == 0 else "-"
    return f"{100 * (slowest - fastest) / fastest:.0f}%"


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
        timing = [k for k in rounds[0] if is_timing(k)]
        if not timing:
            spread_headers = ["spread"]
        elif len(timing) == 1:
            spread_headers = ["spread"]
        else:
            spread_headers = [f"spread of {k}" for k in timing]
        headers = [k for k, _ in settings] + list(rounds[0]) + spread_headers
        print(f"\n### {name}\n\n| {' | '.join(headers)} |\n|{'---|' * len(headers)}")
        for settings, rounds in rows.items():
            cells = [str(v) for _, v in settings]
            cells += [f"{statistics.median(r[k] for r in rounds):,.6g}" for k in rounds[0]]
            if not timing:
                cells.append("-")
            else:
                cells += [spread_text(rounds, k) for k in timing]
            print(f"| {' | '.join(cells)} |")


if __name__ == "__main__":
    main(*sys.argv[1:])
