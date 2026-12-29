# Profiling TradeFlow

The benchmarks say *how fast* the engine is. The programs here help to find out *why*. They
do not change the engine. The results and conclusions are in
[docs/performance/profiling-baseline.md](../docs/performance/profiling-baseline.md).

## Quick start

```bash
# Build in build/profiling: -O3 -DNDEBUG like the benchmarks, plus debug symbols
./profiling/build.sh

# Where does the time of a cancel go? Works without Xcode
./profiling/sample.sh cancel 1000000

# The same with Instruments, then open the recording
./profiling/record_trace.sh time cancel 1000000
open profiling/traces/time_cancel_1000000.trace

# Every experiment, saved in profiling/results/, then shown as tables
./profiling/run_experiments.sh
python3 profiling/report.py profiling/results/<directory>
```

Debug symbols connect machine code to source lines. They do not make the program slower: the
machine code of the engine is identical with and without `-g`. CMake's own `RelWithDebInfo` is
not used, because it compiles with `-O2` and would profile a different program.

## The tools, and what each one teaches

| Tool | Needs Xcode | Question it answers |
|---|---|---|
| `sample` | no | Where is the CPU? It stops the program about every 1 ms and writes down the function. |
| Time Profiler | yes | The same, with a timeline and source lines. |
| CPU Counters | yes | Why is it slow there? The CPU itself counts cache misses, TLB misses and waiting. |
| Allocations | yes | What asks for memory, how often and how much? |
| Cycles and instructions | no | Is the CPU working or waiting? `cancel_profile` prints both. |
| The experiments below | no | What happens if exactly one thing changes? |

A profiler shows where time is spent, but not what would happen without that code. An
experiment does. The main finding about cancels came from an experiment; the profiler alone
would have been misleading.

## Every scenario on its own

| Scenario | Command |
|---|---|
| Time of a cancel, by function | `./profiling/sample.sh cancel 1000000` |
| Time of a snapshot | `./profiling/sample.sh snapshot 100000 1000 random` |
| Growth of the trade history | `./profiling/sample.sh history` |
| Any of these in Instruments | `./profiling/record_trace.sh time cancel 1000000` |
| Allocations | `./profiling/record_trace.sh allocations history` |
| How often a cancel waits for memory | `./profiling/record_trace.sh processing cancel 1000000` |
| Cache and TLB misses | `./profiling/record_trace.sh l1d_miss_sampling cancel 1000000` |
| Page table walks | `./profiling/record_trace.sh data_address_translation_metrics cancel 1000000` |
| Cancels at all six depths | `./profiling/run_experiments.sh cancel` |
| The steps of a cancel | `./profiling/run_experiments.sh steps` |
| Waiting time of the memory of this Mac | `./profiling/run_experiments.sh latency` |
| Sizes, padding, hash table, distances | `./profiling/run_experiments.sh layout` |
| Snapshots with three insertion patterns | `./profiling/run_experiments.sh snapshot` |
| Parts of a history reallocation | `./profiling/run_experiments.sh history` |
| Counters at all depths | `./profiling/run_experiments.sh counters` |
| Memory of one book only | `build/profiling/profiling/memory_layout 1000000 1000` |
| Position of every member of a type | `./profiling/record_layout.sh` |

`ROUNDS=1` in front of `run_experiments.sh` runs an experiment once instead of three times.

## Reading a recording in Instruments

Open it with `open profiling/traces/<name>.trace`.

**Time Profiler**

1. Select the Time Profiler track and look at the Call Tree at the bottom.
2. In the Call Tree options, switch on "Invert Call Tree" to see the functions in which the CPU
   really was. Switch it off again to see who called them.
3. Everything below `profiledCancels` is cancelling. The rest is preparation: `refill` puts the
   cancelled orders back, and `age` runs once at the start.
4. Double-click a function to see its source lines.
5. The Points of Interest track shows a `profiled` bar for every batch.

A sample on a line means "the CPU was held up here". When it waits for memory, that is often the
instruction that *needs* the data, not the one that asked for it.

**CPU Counters**

1. In the mode "CPU Bottlenecks", look at the share of each colour. "Processing" is lost because
   instructions could not finish, usually because of memory.
2. The mode `processing` splits this further. "Critical L1D Cache Miss" means that the CPU did
   nothing while its oldest instruction waited for data.
3. Look only at the `profiled` bars. `trace_counters.py` does this automatically:

```bash
python3 profiling/trace_counters.py profiling/traces/processing_cancel_1000000.trace 20000
```

**Allocations**

Sort by "Total Bytes". For the trade history, there are few blocks, but each is twice as large
as the one before. Use the call tree to see that they come from `TradeHistory::recordTrades`.

macOS lets this instrument look only into programs that allow it. `build.sh` therefore signs the
programs in `build/profiling` with `debug.entitlements`. No setting of the Mac is changed.
Cancels are not recorded this way, because that would be tens of millions of allocations.

To choose other counters by hand: open Instruments, choose CPU Counters, and change the mode or
the list of events in the recording options before you press Record.

## How it is built

**Separate from the benchmarks.** Nothing in `benchmarks/` is used or changed. `order_flow.hpp`
makes the same random choices as the Cancellation benchmark, so that the memory of the book
looks the same. The result is checked against the baseline.

**Preparation is kept apart.** Orders to cancel are chosen before the clock starts and are
replaced after it stops. The cancels run in their own function, `profiledCancels`, that the
compiler may not inline, so every profiler can separate them. `ProfiledRegion` marks them on the
timeline of Instruments.

**`MirrorBook` for the steps of a cancel.** The containers of `OrderBook` are private.
`MirrorBook` uses the same public types and makes the same calls in the same sequence, but can
stop in between. `cancel_steps` first prints a "mirror check", the time of complete cancels. If
that is far from `cancel_profile`, do not trust the steps.

The "without free" rows put the nodes aside with `extract` and `splice` instead of `erase`.
Those calls run different instructions from a normal cancel, so 402 ns against 126 ns shows
room for improvement. It is not an exact allocator cost.

After the caches are emptied, `cancel_steps` either does nothing or loads the data of the next
cancels. Both rows only read memory the book owns. The share of the TLB rests only on the
page-table walk counters.

**Allocations are counted by replacing `operator new`** in the programs that need it. This
includes the engine, without changing it.

## Hardware counters

- `trace_counters.py` only uses windows that lie completely inside a `profiled` region.
  Instruments reads the counters every 0.1 to 1 ms, so the batches have 20,000 cancels here
  instead of 1,000. A cancel is faster with large batches, so compare the counters with each
  other, not with the baseline.
- The scripts were checked with a chain of pointers through 256 MB, which should miss the L1
  cache and its TLB once per step: `./profiling/record_trace.sh l1d_miss_sampling check`.
- "Load misses" counts load instructions. Several reads of one cache line that has not arrived
  yet count several times.
- There is no counter for misses of the L2 cache in Apple's list for this chip.

## What the measurements cost

| Method | Effect |
|---|---|
| Clock around a batch | About 15 ns per batch, so 0.02 ns per cancel |
| `cpuUsage()` around a batch | Runs outside the clock. Its own cycles are measured and subtracted |
| `sample` | Stops the program for a moment 1,000 times per second |
| `ProfiledRegion` | Two calls per batch |
| Batches of 1,000 | Putting orders back changes what is in the caches before the next batch |
| Counting allocations | A few ns per allocation, so times and counts are measured separately where it matters |

Close other programs before a run. Installing something or building at the same time changed
the results by up to 50%.

## Files

| File | Purpose |
|---|---|
| `build.sh`, `run_experiments.sh`, `sample.sh`, `record_trace.sh`, `record_layout.sh` | The commands above |
| `report.py`, `sample_summary.py`, `trace_counters.py`, `counter_options.py` | Turn recordings and results into tables |
| `cancel_profile.cpp`, `cancel_steps.cpp` | Cancels: the real engine, and step by step |
| `memory_latency.cpp` | How long this Mac waits for memory |
| `memory_layout.cpp` | How the data of a book lies in memory |
| `snapshot_profile.cpp`, `history_profile.cpp` | Snapshots and the trade history |
| `order_flow`, `mirror_book`, `measure`, `allocation_log` | Shared code |
| `debug.entitlements` | Lets the Allocations instrument look into these programs |
| `results/` | Saved measurements |
| `traces/` | Recordings. Not in git |
