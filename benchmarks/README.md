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

# Run everything (about 20 minutes) and save benchmarks/results/<date>_<time>_<commit>.json
./benchmarks/run_baseline.sh

# Save only the benchmarks whose name matches a filter
./benchmarks/run_baseline.sh '^DepthSweep'

# Print the main numbers of saved files next to each other
python3 benchmarks/summarize.py benchmarks/results/*.json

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

The two scripts need `python3`.

## What is measured

These benchmarks run with 100, 1,000, 10,000, 100,000 and 1,000,000 resting orders.

| Name | One operation |
|---|---|
| `Insertion` | Add a GTC limit order that does not trade. 90% join an existing price level, 10% create a new one. |
| `Cancellation` | Cancel a random live order. |
| `MatchSingleFill` | An order that completely fills the oldest order at the best price: 1 fill. |
| `MatchSweep` | An order that fills 10 orders and empties the 5 best price levels: 10 fills. |
| `MatchPartialResting` | An order that is smaller than the oldest order at the best price. That order stays in the book with a smaller quantity: 1 fill. |
| `MatchPartialIncoming` | An order that is twice as large as the only order it can match. Half of it is filled, the rest stays in the book: 1 fill. |
| `Mixed` | 50% inserts, 40% cancels, 10% matching orders with one fill, in random order. |
| `Snapshot` | `getSnapshot()`: copy every resting order. |
| `HistoryGrowth` | Like `MatchSingleFill`, but the trade history grows to 5 million trades. |

`InsertionRandomIds`, `CancellationRandomIds` and `MixedRandomIds` are the same as the
benchmarks without `RandomIds`, but the order ids are random numbers instead of 1, 2, 3, ...

In the benchmarks above, a larger book also has more price levels. Two more groups change
one thing at a time. They only measure throughput:

| Name | Changes | Stays the same |
|---|---|---|
| `LevelSweep` | 50 to 25,000 price levels per side | 100,000 orders |
| `DepthSweep` | 100,000 to 1,000,000 orders, also 200,000, 300,000, 500,000 and 750,000 | 1,000 price levels per side |

`Memory` measures the bytes that a book uses, not time. Ignore its `Time` column.

The names are registered in `order_benchmarks.cpp`, `snapshot_benchmarks.cpp`,
`history_benchmarks.cpp` and `memory_benchmarks.cpp`. `scenarios.cpp` prepares the books and
the orders, and `measure.cpp` times them.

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
of the target, and within 0.1% at 1,000,000 orders. The two benchmarks with partial fills
need no restoring, because every order leaves the depth as it was. `Mixed` adds as many orders as it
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

**Random ids are never equal.** They are made from 1, 2, 3, ... with a calculation that can
be undone, so two orders cannot get the same id.

**Memory is what the allocator reports.** `Memory` compares the allocated bytes before and
after building a book. This includes the rounding of the allocator, but not the empty trade
history. It only works on macOS.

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
3. Commit first. The name of the result file contains the commit, and ends in `-dirty` when
   tracked files had changes that are not in that commit.
4. Run `run_baseline.sh` at least three times and look at the spread with `summarize.py`.
5. Compare only results with the same Mac, macOS, compiler and flags. The `context` in the
   file has these.

To find out whether a change made the engine faster, run the old and the new version at
least three times each, and alternate them: old, new, old, new, old, new. Only trust a
difference when every new run is faster than every old run. The 5 repetitions inside one
run do not replace this. They follow each other within seconds, so they agree even when
the whole run was disturbed.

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

## Baseline

`results/2026-12-28_1933_1a53097.json`: December 28, 2026, 7:33 PM (New York), commit `1a53097`
without other changes. Apple M4 Pro, 24 GB, macOS 26.6.2, Apple clang 21.0.0, `-O3 -DNDEBUG`.
It is the last of three runs of the same program. The other two started at 6:52 PM and 7:13 PM
and are also in `results/`. This one was chosen because the Mac was the quietest.

Throughput is the median of 5 repetitions. Times are in ns unless a unit is given.

| Benchmark | Orders | Operations/s | per operation | p50 | p95 | p99 | p99.9 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Insertion | 100 | 27.0 M | 37 | 42 | 42 | 83 | 84 |
| Insertion | 1,000 | 24.9 M | 40 | 42 | 42 | 84 | 84 |
| Insertion | 10,000 | 19.4 M | 52 | 42 | 84 | 84 | 125 |
| Insertion | 100,000 | 17.0 M | 59 | 42 | 84 | 125 | 125 |
| Insertion | 1,000,000 | 14.3 M | 70 | 42 | 125 | 167 | 334 |
| Cancellation | 100 | 47.8 M | 21 | 41 | 42 | 42 | 83 |
| Cancellation | 1,000 | 32.0 M | 31 | 41 | 42 | 83 | 84 |
| Cancellation | 10,000 | 25.8 M | 39 | 42 | 83 | 84 | 84 |
| Cancellation | 100,000 | 18.0 M | 56 | 42 | 84 | 125 | 167 |
| Cancellation | 1,000,000 | 2.8 M | 356 | 416 | 583 | 666 | 750 |
| MatchSingleFill | 100 | 25.4 M | 39 | 42 | 84 | 84 | 750 |
| MatchSingleFill | 1,000 | 23.5 M | 43 | 42 | 42 | 84 | 709 |
| MatchSingleFill | 10,000 | 24.2 M | 41 | 42 | 83 | 84 | 834 |
| MatchSingleFill | 100,000 | 22.8 M | 44 | 42 | 83 | 84 | 791 |
| MatchSingleFill | 1,000,000 | 20.7 M | 48 | 42 | 83 | 84 | 334 |
| MatchSweep | 100 | 2.7 M | 372 | 375 | 458 | 500 | 1,375 |
| MatchSweep | 1,000 | 2.6 M | 388 | 375 | 458 | 500 | 1,333 |
| MatchSweep | 10,000 | 2.7 M | 376 | 375 | 417 | 458 | 1,292 |
| MatchSweep | 100,000 | 2.7 M | 375 | 375 | 417 | 459 | 1,250 |
| MatchSweep | 1,000,000 | 2.7 M | 371 | 375 | 417 | 417 | 1,250 |
| MatchPartialResting | 100 | 57.4 M | 17 | 0 | 42 | 42 | 625 |
| MatchPartialResting | 1,000 | 61.5 M | 16 | 0 | 42 | 42 | 667 |
| MatchPartialResting | 10,000 | 61.6 M | 16 | 0 | 42 | 42 | 833 |
| MatchPartialResting | 100,000 | 62.1 M | 16 | 0 | 42 | 42 | 666 |
| MatchPartialResting | 1,000,000 | 62.0 M | 16 | 0 | 42 | 42 | 125 |
| MatchPartialIncoming | 100 | 15.6 M | 64 | 42 | 84 | 84 | 750 |
| MatchPartialIncoming | 1,000 | 15.8 M | 63 | 42 | 84 | 84 | 833 |
| MatchPartialIncoming | 10,000 | 15.4 M | 65 | 83 | 84 | 84 | 834 |
| MatchPartialIncoming | 100,000 | 15.5 M | 64 | 42 | 84 | 84 | 792 |
| MatchPartialIncoming | 1,000,000 | 15.8 M | 63 | 83 | 84 | 84 | 167 |
| Mixed | 100 | 30.2 M | 33 | 41 | 42 | 83 | 84 |
| Mixed | 1,000 | 23.6 M | 42 | 42 | 83 | 84 | 125 |
| Mixed | 10,000 | 16.0 M | 62 | 42 | 84 | 125 | 125 |
| Mixed | 100,000 | 13.6 M | 74 | 83 | 125 | 166 | 208 |
| Mixed | 1,000,000 | 4.5 M | 222 | 84 | 584 | 667 | 792 |
| Snapshot | 100 | 3.1 M | 323 | 291 | 333 | 334 | 458 |
| Snapshot | 1,000 | 431 k | 2,319 | 2,333 | 2,584 | 2,833 | 3,375 |
| Snapshot | 10,000 | 13 k | 75.2 µs | 74.9 µs | 76.6 µs | 80.6 µs | 99.8 µs |
| Snapshot | 100,000 | 902 | 1.1 ms | 1.4 ms | 1.4 ms | 1.5 ms | 1.7 ms |
| Snapshot | 1,000,000 | 9.4 | 106.0 ms | 102.9 ms | 105.2 ms | – | – |

A p50 of 0 means that the operation usually ended before the clock moved.

### Variation

Every throughput benchmark was compared between the three runs, from fastest to slowest:

- Half of them differ by less than 4.3%, and 9 out of 10 by less than about 11%.
- The benchmarks with random ids differ by up to 41% at 1,000,000 orders. Their second run
  was much slower than the other two, so something else was probably using the Mac. The first
  and third run differ by less than 7% there.
- `Insertion` was 6 to 10% faster in the first run than in the third, at every size. The cause is not known.

So a difference below about 10% between two single runs means nothing.

- p50, p95 and p99 of fast operations are mostly equal or one clock step apart. p99.9 varies
  more.
- `Snapshot` with 100,000 orders switches between about 1.0 and 1.4 ms. The cause is not known.
- `max_ns` is one single operation. It often shows an interruption by macOS, not the engine.

### What the numbers show

**The slowdown of cancels is gradual and starts between 100,000 and 200,000 orders.** From
`DepthSweep`, in ns per operation, with memory from `Memory`:

| Orders | 100,000 | 200,000 | 300,000 | 500,000 | 750,000 | 1,000,000 |
|---|---:|---:|---:|---:|---:|---:|
| Insertion | 71 | 71 | 68 | 68 | 73 | 70 |
| Cancellation | 55 | 82 | 135 | 227 | 289 | 355 |
| Mixed | 79 | 92 | 115 | 162 | 204 | 222 |
| Snapshot, per order | 9 | 15 | 23 | 52 | 83 | 105 |
| Memory of the book | 12 MB | 24 MB | 37 MB | 63 MB | 91 MB | 125 MB |

**A resting order uses 121 to 126 bytes in a large book**, although an `Order` is 40 bytes. The
node in the list of its price level takes 64 bytes, the node in the id index 48, and the
index table 8 to 13. The 16 MB L2 cache is therefore full at about 135,000 orders, which is
where cancels begin to slow down. A cancel goes to random orders, so a larger book means
more waiting for main memory. This fits the numbers, but cache misses were not counted.

**Insertion depends on the number of levels, not on the number of orders.** With 1,000 levels
it takes about 70 ns for every number of orders. That `Insertion` in the first table gets slower
between 100,000 and 1,000,000 orders comes from its extra levels. From `LevelSweep`, with
100,000 orders:

| Levels per side | 50 | 250 | 1,000 | 5,000 | 25,000 |
|---|---:|---:|---:|---:|---:|
| Insertion | 48 ns | 57 ns | 70 ns | 96 ns | 127 ns |
| Cancellation | 56 ns | 55 ns | 56 ns | 58 ns | 97 ns |
| MatchSingleFill | 43 ns | 44 ns | 44 ns | 45 ns | 50 ns |
| Snapshot | 1.4 ms | 1.1 ms | 0.9 ms | 0.5 ms | 0.5 ms |

An insert searches its level in a `std::map`, which takes more steps when there are more levels.
With 25,000 levels there are only 2 orders per level, so cancels also remove many levels.
Why snapshots get faster with more levels was not examined.

**Ids in order make insertion look better than it is.** In ns per operation:

| Orders | 100 | 1,000 | 10,000 | 100,000 | 1,000,000 |
|---|---:|---:|---:|---:|---:|
| Insertion, ids in order | 37 | 40 | 52 | 59 | 70 |
| Insertion, random ids | 40 | 45 | 62 | 75 | 138 |
| Cancellation, ids in order | 21 | 31 | 39 | 56 | 356 |
| Cancellation, random ids | 25 | 35 | 44 | 61 | 344 |
| Mixed, ids in order | 33 | 42 | 62 | 74 | 222 |
| Mixed, random ids | 38 | 46 | 70 | 84 | 284 |

The id index is a `std::unordered_map`, and here the hash of a number is the number itself. Ids
in order therefore use neighbouring places in the table, and random ids jump through it. An
insert in a book of 1,000,000 orders takes about twice as long with random ids. Cancels hardly
change in large books: they already chose random orders.

**A partial fill is cheap when the resting order stays, and expensive when a remainder rests.**
16 ns if only a quantity changes, about 40 ns if the resting order is removed, and about 64 ns if
the remainder of the new order also has to be added to the book.

**Matching hardly depends on the size of the book**, because it only touches the best levels.
This is also a limit of the benchmark: restoring the book keeps those orders in the cache.

**A snapshot of 1,000,000 orders takes about 0.1 s.** The orders of a level are scattered in
memory. In a separate experiment with the same orders added level by level, so that they were
neighbours, it took 5.5 ms.

**p99.9 of orders with one fill is mostly 600 to 850 ns** because of the trade history. (It is
lower with 1,000,000 orders; why was not examined.) Each time it reaches a
new 16 KB page of memory, macOS has to provide it. That is once per 683 trades, and in a
separate experiment the slow orders were exactly 682 or 683 trades apart.

### Growth of the trade history

5 million trades use 120 MB, but 201 MB is allocated, because the vector doubles its
capacity. It grew 24 times. While it grows, the old and the new block exist together: 302 MB
in the last step. The one order that causes the growth has to wait. With 1,000 resting
orders:

| New size | 1 MB | 3 MB | 6 MB | 12 MB | 25 MB | 50 MB | 100 MB | 201 MB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Latency | 0.05 ms | 0.11 ms | 0.18 ms | 0.33 ms | 0.62 ms | 1.3 ms | 2.6 ms | 6.2 ms |

A normal order takes about 42 ns. These few orders are too rare to appear in p99.9; look at
`realloc_max_ns` and `realloc_to_..._ns`.

### Limits

- One thread, one Mac, and invented order flow. It says nothing about networks or real data.
- Market orders and FAK orders are not measured.
- `MatchPartialIncoming` always trades at one price, so its orders stay in the cache.
- Only the books of `Cancellation` and `Mixed` are aged. `Memory` is measured in a new book.
- The first operations of a batch run just after untimed work on the same book, so the caches
  are warmer than after a pause.
- With 100 orders, a batch is short: 160 to 650 ns, except for `Snapshot`. The clock readings are
  then a few percent of the result.
