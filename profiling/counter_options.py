#!/usr/bin/env python3
"""Prints recording options for xctrace that select one set of hardware counters.

    python3 profiling/counter_options.py <mode>
"""

import json
import sys

# mode: the group that Instruments has it in
MODES = {
    "bottlenecks": "bottleneck",  # what the CPU does with its time
    "processing": "bottleneck",  # how often it waits for memory
    "l1d_miss_sampling": "bottleneck",  # misses of the first cache and its TLB
    "data_address_translation_metrics": "metrics",  # misses of both TLBs
    "l1d_metrics": "metrics",
}


def main(mode):
    if mode not in MODES:
        sys.exit(f"unknown mode, use one of: {' '.join(MODES)}")
    json.dump({"CPU Counters": {
        "allEventsAndFormulas": [],
        "configurationType": {"guided": {}},
        "countingLevel": "EL0",  # only the program, not macOS
        "pmiEventAliasOrMnemonic": "",
        "pmiThreshold": 1000000,
        "processBucketSize": 10,
        "sampleByTime": True,
        "selectedCountingMode": {"analysisMode": MODES[mode], "countingMode": mode},
        "selectedCountingModeDisplayName": mode,
        "useDebuggingInformation": False,
        "useHighFrequencyForGuidedMode": True,
        "useHighFrequencyForManualMode": False,
    }}, sys.stdout, indent=1)


if __name__ == "__main__":
    main(*sys.argv[1:])
