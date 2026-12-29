#!/usr/bin/env python3
"""Adds up the samples of one function in the output of `sample`.

    python3 profiling/sample_summary.py <file> <function>

Every sample is counted for the function in which the CPU was at that moment. For
code inside cancelOrder, the source line that led there is shown too.
"""

import collections
import re
import sys

LINE = re.compile(r"^([ +!:|]*)(\d+) (.*?)  \(in ([^)]*)\)(.*)$")


def short(name):
    name = name.replace("(anonymous namespace)::", "")
    while re.search(r"<[^<>]*>", name):  # no template arguments
        name = re.sub(r"<[^<>]*>", "", name)
    return re.sub(r"\[abi:\w+\]", "", name.split("(")[0]).split("::")[-1]


def main(path, root):
    stack = []  # (depth, own samples, label)
    total = 0
    counts = collections.Counter()

    def close(depth):
        nonlocal total
        while stack and stack[-1][0] >= depth:
            _, own, label = stack.pop()
            if label:
                counts[label] += own
                total += own

    tree = open(path).read().split("Call graph:")[1].split("Total number in stack")[0]
    for text in tree.splitlines():
        match = LINE.match(text)
        if not match:
            continue
        prefix, samples, name, library, rest = match.groups()
        depth, samples = len(prefix), int(samples)
        close(depth)
        parent = stack[-1] if stack else None
        if parent:
            parent[1] -= samples

        inside = root in name or (parent and parent[2])
        if not inside:
            label = None
        elif library.startswith("libsystem_malloc") or "operator delete" in name or \
                "operator new" in name or name.startswith("DYLD-STUB$$free") or "bzero" in name or \
                (parent and parent[2] and parent[2].startswith("memory allocator")):
            label = "memory allocator"
        else:
            label = short(name)
        # The line in the engine through which the samples came.
        call = re.search(r"order_book\.cpp:\d+", rest)
        via = call.group() if call and "cancelOrder" in name else None
        if label and not via and parent and parent[2]:
            via = (re.search(r"order_book\.cpp:\d+", parent[2]) or [None])[0]
        if label:
            stack.append([depth, samples, f"{label} via {via}" if via else label])
        else:
            stack.append([depth, samples, None])
    close(0)

    merged = collections.Counter()
    for label, own in counts.items():
        merged["cancelOrder itself" if label.startswith("cancelOrder") else label] += own
    print(f"{total} samples inside {root}")
    for label, own in merged.most_common():
        if own / total >= 0.005:
            print(f"  {100 * own / total:5.1f}%  {label}")


if __name__ == "__main__":
    main(*sys.argv[1:])
