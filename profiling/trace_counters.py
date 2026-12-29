#!/usr/bin/env python3
"""Reads the hardware counters of a trace, only for the time spent on the profiled work.

    python3 profiling/trace_counters.py <trace> <operations per profiled region>

Instruments adds the counters up in windows of about 1 ms. Only the windows that lie
completely inside a region marked by ProfiledRegion are used.
"""

import bisect
import collections
import json
import os
import subprocess
import sys
import xml.etree.ElementTree as ElementTree


os.environ.setdefault("DEVELOPER_DIR", "/Applications/Xcode.app/Contents/Developer")


def table(trace, schema):
    """The rows of one table, as dictionaries of (value, text)."""
    xpath = f'/trace-toc/run[@number="1"]/data/table[@schema="{schema}"]'
    xml = subprocess.run(["xcrun", "xctrace", "export", "--input", trace, "--xpath", xpath],
                         check=True, capture_output=True).stdout
    root = ElementTree.fromstring(xml)
    columns = [c.find("mnemonic").text for c in root.iter("col")]
    known = {e.get("id"): e for e in root.iter() if e.get("id")}  # repeated values are references
    for row in root.iter("row"):
        cells = [known.get(cell.get("ref"), cell) for cell in row]
        yield {name: (cell.text, cell.get("fmt")) for name, cell in zip(columns, cells)}


def main(trace, operations):
    operations = int(operations)
    regions = sorted((int(r["start"][0]), int(r["duration"][0]))
                     for r in table(trace, "OSSignpostIntervals") if r["name"][1] == "profiled")
    starts = [start for start, _ in regions]
    nanoseconds = sum(duration for _, duration in regions) / (len(regions) * operations)

    windows = collections.defaultdict(dict)
    ratios = set()
    for row in table(trace, "MetricTable"):
        start, duration = int(row["timestamp"][0]), int(row["duration"][0])
        i = bisect.bisect_right(starts, start) - 1
        if i < 0 or start + duration > regions[i][0] + regions[i][1]:
            continue
        name = row["pmi-event"][1]
        windows[start, duration][name] = float(row["metric-value"][0])
        if row["is-ratio"][0] == "1":
            ratios.add(name)

    if not windows:
        sys.exit("no window lies inside a profiled region, use larger batches")
    cycles = sum(w["cycle"] for w in windows.values())
    done = sum(duration for _, duration in windows) / nanoseconds  # operations in the windows
    result = {"windows": len(windows), "ns": round(nanoseconds, 1), "cycles": round(cycles / done, 1)}
    for name in sorted({n for w in windows.values() for n in w} - {"cycle"}):
        if name in ratios:
            value = sum(w.get(name, 0) * w["cycle"] for w in windows.values()) / cycles
            result[f"{name} (share)"] = round(value, 3)
        else:
            result[f"{name} (per operation)"] = round(
                sum(w.get(name, 0) for w in windows.values()) / done, 2)
    print(json.dumps(result))


if __name__ == "__main__":
    main(*sys.argv[1:])
