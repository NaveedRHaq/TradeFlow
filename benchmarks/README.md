# TradeFlow benchmarks

Measures how fast the order book is today, so that later changes can be compared
with it. Nothing in the engine was changed for this. The benchmarks use
[Google Benchmark](https://github.com/google/benchmark) 1.10.0, which CMake
downloads only when the benchmarks are switched on.

## Commands

Run these from the root of the repository.

```bash
# Configure and build
cmake -S . -B build/release-bench -DCMAKE_BUILD_TYPE=Release -DTRADEFLOW_BUILD_BENCHMARKS=ON
cmake --build build/release-bench

# Run everything (about 7 minutes) and save benchmarks/results/<date>_<time>_<commit>.json
./benchmarks/run_baseline.sh

# Run a quick subset and look at it in the terminal
build/release-bench/benchmarks/tradeflow_benchmarks --benchmark_filter='/(100|1000)/' --benchmark_min_time=0.1s

# List the names, to choose a filter (a regular expression)
build/release-bench/benchmarks/tradeflow_benchmarks --benchmark_list_tests

# Export a subset as JSON or CSV
build/release-bench/benchmarks/tradeflow_benchmarks --benchmark_filter='^Insertion/Latency' \
    --benchmark_out=insertion.json --benchmark_out_format=json
build/release-bench/benchmarks/tradeflow_benchmarks --benchmark_filter='^Insertion/Latency' \
    --benchmark_out=insertion.csv --benchmark_out_format=csv
```

CSV has one trap: the columns come from the first benchmark that runs. In a Release
build, values that only later benchmarks have are dropped without a warning. Export
one group at a time, as above, or use JSON.

`run_baseline.sh` needs `python3` to put the results in one file. To print the main
numbers of a saved file:

```bash
python3 - benchmarks/results/2026-12-28_1750_6274e76-dirty.json <<'PYTHON'
import json, sys
for b in json.load(open(sys.argv[1]))["benchmarks"]:
    if b["run_type"] == "aggregate" and b["aggregate_name"] != "median":
        continue
    if b["run_type"] == "iteration" and b["repetitions"] > 1:
        continue
    names = ("ns_per_op", "p50_ns", "p95_ns", "p99_ns", "p999_ns")
    print(b["run_name"].split("/iterations")[0], {n: round(b[n], 1) for n in names if n in b})
PYTHON
```

## What is measured

Every benchmark runs with 100, 1,000, 10,000, 100,000 and 1,000,000 resting orders.

| Name | One operation |
|---|---|
| `Insertion` | Add a GTC limit order that does not trade. 90% join an existing price level, 10% create a new one. |
| `Cancellation` | Cancel a random live order. |
| `MatchSingleFill` | An order that completely fills the oldest order at the best price: 1 fill. |
| `MatchSweep` | An order that fills 10 orders and empties the 5 best price levels: 10 fills. |
| `Mixed` | 50% inserts, 40% cancels, 10% matching orders with one fill, in random order. |
| `Snapshot` | `getSnapshot()`: copy every resting order. |
| `HistoryGrowth` | Like `MatchSingleFill`, but the trade history grows to 5 million trades. |

The code is in `order_benchmarks.cpp`, `snapshot_benchmarks.cpp` and
`history_benchmarks.cpp`. `scenarios.cpp` prepares the books and the orders.

## How to read the results

- `ns_per_op` and `items_per_second` are the throughput, per operation of the table
  above. `fills_per_second` and `orders_copied_per_second` are the same time expressed
  in fills and copied orders.
- `Time` is the time of one *iteration*, and an iteration is a batch of `batch_size`
  operations. Use `ns_per_op` instead. `CPU` also contains the preparation that is not
  timed, so ignore it.
- Each throughput benchmark runs 5 times. The output has every run and their `mean`,
  `median`, `stddev` and `cv` (standard deviation divided by the mean).
- `p99_ns` = 125 means that 99% of the operations took 125 ns or less. `p999_ns` is
  p99.9. `samples` is the number of operations behind the percentiles.
- `depth_target`, `depth_min` and `depth_max` show how full the book was.
- `history_trades_max`, `history_bytes_max` and `book_rebuilds` show how large the trade
  history became, and how often the book was replaced to limit it.

### The clock is coarse

The clock advances in steps of about 42 ns (1/24 MHz = 41.67 ns, which the output rounds
to 41 or 42). One operation can therefore only measure as 0, 42, 83, 125, ... ns. For
anything faster than about 200 ns:

- A percentile only says between which steps the operation was. A change from 42 to 83
  is one step and may be a very small difference.
- Compare `ns_per_op` instead. It times a whole batch, so the steps hardly matter.

Reading the clock takes time too. `clock_step_ns` and `clock_overhead_ns` in the
`context` of the output are measured at the start of every run; the overhead was 13 to
15 ns. It is included in the latencies and *not* subtracted, because it is not a constant:
the processor overlaps a part of it with the operation.

## Design decisions

**Throughput and latency are separate.** Two clock readings around every operation would
slow down a throughput measurement. A batch hides slow single operations. So throughput
times batches, and latency times every operation.

**Only engine calls are timed.** Orders, cancel targets and checks are prepared outside
the timed part, which uses Google Benchmark's manual timing. `PauseTiming()` was not used
because its own overhead is large compared with a short batch.

**The book is restored after every batch.** A batch is 10% of the book, but never more than
1,000 operations (for `MatchSweep`: 1 to 10 orders). The depth therefore stays within 10%
of the target, and within 0.1% at 1,000,000 orders. `Mixed` adds as many orders as it
removes and stays within 5% at 100 orders and 1% from 10,000 orders.

**The workload is always the same sequence.** It comes from `std::mt19937_64` with a fixed seed,
without the standard distributions, which may differ between libraries.

**Shape of the book.** Both sides have the same number of orders. Levels near the best
price are fuller, by about a factor of two compared with the average.

| Orders | Levels per side | Orders per level (average) |
|---:|---:|---:|
| 100 | 10 | 5 |
| 1,000 | 25 | 20 |
| 10,000 | 100 | 50 |
| 100,000 | 250 | 200 |
| 1,000,000 | 1,000 | 500 |

These numbers are a choice, not taken from a real market. `MatchSweep` adds levels with 2
orders each at the best prices, so that one order can empty several levels. `Mixed` adds a
best level with 5 to 100 orders.

**Cancels in `Mixed` avoid the best level.** Matching orders take orders from the best level,
and one fifth of the inserts refill it. Cancels choose from all other levels. This way it is
known in advance that every cancel will find its order.

**The books for `Cancellation` and `Mixed` are aged.** In a new book, orders that arrived
together are neighbours in memory. Cancels scatter them. Before this was added, a cancel in
a book of 1,000,000 orders took between 271 and 398 ns, depending only on how long the
benchmark ran. Now random orders are replaced first, three times as many as there are.

**The trade history is limited.** It cannot be cleared, so the book is replaced, outside
the timed part, once it holds 1,000,000 trades (24 MB). `HistoryGrowth` has no limit.

**Every benchmark runs in its own process** (in `run_baseline.sh`). In one process, a
benchmark reuses memory that an earlier one freed. That made the growth of the trade
history look up to four times faster for every size except the first. When you run several
benchmarks with one command, this effect is there.

**Destruction is not timed.** The trades and snapshots that the engine returns are
destroyed after the clock is stopped, in every benchmark. Your program does pay for that.

**The benchmarks check themselves.** After each batch, outside the timed part: inserts did
not trade, cancels found their order, matches had the expected number of fills, snapshots
were complete, and the book has the right size. A failed check stops the run.

**Percentiles need samples.** A percentile is left out when fewer than 10 samples lie beyond
it. Most latency benchmarks have 1,000,000 samples. Snapshots have 20,000, or 10,000 at
100,000 orders and 300 at 1,000,000 orders, because one takes about 0.1 s there. That is
enough for p95, but not for p99.

## Reproducing results on Apple Silicon

1. Connect the Mac to mains power and switch Low Power Mode off (System Settings, Energy or
   Battery).
2. Close other apps. Check Activity Monitor for background work such as Spotlight indexing
   (`corespotlightd`) or photo analysis (`mediaanalysisd`).
3. Run `run_baseline.sh` twice. If the second run differs more than the numbers under
   "Variation", something else was using the machine.
4. Compare only results with the same Mac, macOS, compiler and flags. The `context` in the
   file has these. Also compare the medians, not single runs.

Things to know:

- **Cores.** macOS has no way to pin a thread to a core: the affinity call is "not supported"
  on this Mac, and Google Benchmark prints a harmless warning about it. The system chooses
  between performance and efficiency cores, using the *quality of service* (QoS) of a thread
  as a hint. The output shows it as `thread_qos`. In the baseline it was the highest class,
  "user interactive", without any special setting. That makes a performance core likely, but
  does not reserve one.
- **Background mode is much slower.** With `taskpolicy -b`, the same benchmarks took 3.5 to
  4.5 times as long. `thread_qos` does not show that mode. Do not start benchmarks from a
  background job.
- **Heat.** `pmset -g therm` shows whether macOS has recorded a thermal warning. A laptop
  without a fan is more likely to slow down during a long run.
- **Sleep.** `run_baseline.sh` uses `caffeinate`, which prevents idle sleep until the script
  ends. It changes no settings.
- **Cache sizes** in the output are those of the efficiency cores. The performance cores of
  an M4 Pro have 16 MB of L2 cache per cluster, not 4 MB.

## First baseline

`results/2026-12-28_1750_6274e76-dirty.json`: December 28, 2026, 5:50 PM (New York). Apple M4
Pro, 24 GB, macOS 26.6.2, Apple clang 21.0.0, `-O3 -DNDEBUG`. The engine is that of commit
`6274e76`; "dirty" is there because the change to `CMakeLists.txt` was not committed yet.
Normal desktop apps were open.

Throughput is the median of 5 runs. Times are in ns unless a unit is given.

| Benchmark | Orders | Operations/s | per operation | p50 | p95 | p99 | p99.9 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Insertion | 100 | 27.6 M | 36 | 42 | 42 | 83 | 84 |
| Insertion | 1,000 | 25.1 M | 40 | 42 | 42 | 84 | 84 |
| Insertion | 10,000 | 19.5 M | 51 | 42 | 84 | 84 | 125 |
| Insertion | 100,000 | 17.4 M | 58 | 42 | 84 | 125 | 125 |
| Insertion | 1,000,000 | 14.6 M | 68 | 42 | 125 | 167 | 334 |
| Cancellation | 100 | 46.4 M | 22 | 41 | 42 | 83 | 84 |
| Cancellation | 1,000 | 32.5 M | 31 | 41 | 42 | 83 | 125 |
| Cancellation | 10,000 | 25.7 M | 39 | 42 | 83 | 84 | 125 |
| Cancellation | 100,000 | 17.2 M | 58 | 42 | 125 | 125 | 208 |
| Cancellation | 1,000,000 | 2.7 M | 377 | 417 | 584 | 667 | 833 |
| MatchSingleFill | 100 | 24.7 M | 40 | 42 | 84 | 84 | 667 |
| MatchSingleFill | 1,000 | 23.1 M | 43 | 42 | 83 | 84 | 708 |
| MatchSingleFill | 10,000 | 23.6 M | 42 | 42 | 83 | 84 | 792 |
| MatchSingleFill | 100,000 | 22.5 M | 44 | 42 | 83 | 84 | 750 |
| MatchSingleFill | 1,000,000 | 20.7 M | 48 | 42 | 83 | 84 | 333 |
| MatchSweep | 100 | 2.6 M | 385 | 375 | 459 | 500 | 1,167 |
| MatchSweep | 1,000 | 2.5 M | 400 | 416 | 459 | 500 | 1,125 |
| MatchSweep | 10,000 | 2.6 M | 386 | 375 | 417 | 459 | 1,292 |
| MatchSweep | 100,000 | 2.6 M | 382 | 375 | 417 | 459 | 1,167 |
| MatchSweep | 1,000,000 | 2.6 M | 382 | 375 | 417 | 459 | 1,333 |
| Mixed | 100 | 30.1 M | 33 | 41 | 42 | 83 | 84 |
| Mixed | 1,000 | 23.6 M | 42 | 42 | 83 | 84 | 125 |
| Mixed | 10,000 | 16.0 M | 62 | 42 | 84 | 125 | 166 |
| Mixed | 100,000 | 13.4 M | 74 | 83 | 125 | 166 | 208 |
| Mixed | 1,000,000 | 4.4 M | 225 | 84 | 625 | 708 | 792 |
| Snapshot | 100 | 3.1 M | 318 | 292 | 334 | 375 | 458 |
| Snapshot | 1,000 | 435 k | 2,297 | 2,417 | 2,750 | 2,792 | 3,083 |
| Snapshot | 10,000 | 13 k | 74.1 µs | 73.8 µs | 75.4 µs | 80.5 µs | 100.1 µs |
| Snapshot | 100,000 | 851 | 1.2 ms | 1.4 ms | 1.4 ms | 1.5 ms | 1.8 ms |
| Snapshot | 1,000,000 | 9.3 | 107.1 ms | 107.3 ms | 109.7 ms | – | – |

In fills per second: `MatchSingleFill` 21 to 25 million, `MatchSweep` 25 to 26 million.

### Variation

`results/2026-12-28_1743_6274e76-dirty.json` is the same suite, seven minutes earlier, while
Spotlight was indexing.

- Throughput: the medians of the two runs differ by 0.8% typically and 5.2% at most
  (`Mixed`, 1,000,000 orders). Treat a difference below about 5% as noise.
- Latency: p50, p95 and p99 of the fast operations are equal or differ by one clock step.
  p99.9 varies more, by up to a factor of three.
- `Snapshot` with 100,000 orders switches between about 1.0 and 1.4 ms. The cause is not
  known. Its median latency was 1.0 ms in one run and 1.4 ms in the other.
- `max_ns` is one single operation. It often shows an interruption by macOS, not the engine.

### What the numbers show

- **Cancellation is about 6 times slower at 1,000,000 orders than at 100,000.** A cancel goes to
  a random place in memory. The book is then far larger than the 16 MB L2 cache, so this is
  most likely time spent waiting for main memory.
- **A snapshot of 1,000,000 orders takes about 0.1 s**, or 107 ns per order, against 2 to 3 ns
  in a small book. The orders of a level are scattered in memory. In an experiment with
  the same orders added level by level, so that they were neighbours, it took 5.5 ms.
- **Matching hardly depends on the size of the book**, because it only touches the best levels.
  This is also a limit of the benchmark: restoring the book keeps those orders in the cache.
- **Insertion slows down only a little**, from 36 to 68 ns. Order ids go up by one here. Random
  ids would probably be slower in a large book, but that was not measured.
- **p99.9 of matching is about 700 ns** because of the trade history. Each time it reaches a new
  16 KB page of memory, macOS has to provide it. That is once per 683 trades, and the slow
  orders were found exactly 682 or 683 trades apart.

### Growth of the trade history

5 million trades use 120 MB, but 201 MB is allocated, because the vector doubles its
capacity. It grew 24 times. While it grows, the old and the new block exist together: 302 MB
in the last step. The one order that causes the growth has to wait. With 1,000 resting
orders:

| New size | 1 MB | 3 MB | 6 MB | 12 MB | 25 MB | 50 MB | 100 MB | 201 MB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Latency | 0.04 ms | 0.10 ms | 0.19 ms | 0.33 ms | 0.61 ms | 1.2 ms | 2.5 ms | 5.8 ms |

A normal order takes about 42 ns. These few orders are too rare to appear in p99.9; look at
`realloc_max_ns` and `realloc_to_..._ns`. The largest step took 5 to 6 ms at every book size.

### Limits

- One thread, one Mac, and invented order flow. It says nothing about networks or real data.
- Matching uses limit orders that are filled completely. Market orders, FAK orders and
  partial fills are not measured.
- The books of `Insertion`, the matching benchmarks and `Snapshot` are not aged.
- The first operations of a batch run just after untimed work on the same book, so the caches
  are warmer than after a pause.
- With 100 orders, a batch takes 200 to 400 ns, except for `Snapshot`. The clock readings are
  then a few percent of the result.
