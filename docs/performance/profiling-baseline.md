# Profiling baseline

Where the time goes in TradeFlow, and why. Measured on December 28, 2026 (New York) at commit
`ac6801b`, before any optimization. The engine was not changed.

Every claim has one of these labels:

- **Measured**: a number from this Mac, with the command to repeat it.
- **Conclusion**: the explanation that fits the measurements best. An experiment supports it, but
  no tool shows it directly.
- **Hypothesis**: plausible, not tested. All of them are in [Not confirmed](#not-confirmed).

## Summary

1. **Cancels get slower because the CPU waits for memory, not because it does more work.** From
   100,000 to 1,000,000 orders, a cancel needs 16% more instructions but 6 times as many cycles.
2. **A cancel is much slower with the two frees than without them.** At 1,000,000 orders a
   complete cancel takes 402 ns. A cancel that puts the nodes aside with `extract` and `splice`
   instead of `erase` takes 126 ns. Those paths run different instructions, so 126 ns is not an
   exact allocator cost. The gap shows room for improvement. The extra instructions keep the CPU
   from overlapping the memory waits of several cancels.
3. **Hash collisions, load factor and price-level removal are not the reason.**
4. **Snapshots get faster with more levels because the lists get shorter.** The CPU can then
   start on the next lists while it still waits for the current one.
5. **A growing trade history stops one order for up to 6.4 ms.** About two thirds of that is macOS
   preparing new memory pages, and one third is copying.

## Concepts

| Term | Meaning |
|---|---|
| Cycle | One tick of the CPU, here about 4.5 per ns. |
| Cache line | Memory is loaded in blocks of 128 bytes. |
| L1, L2 | Small, fast memories in the CPU: 128 KB per core, and 16 MB shared by 4 performance cores. |
| Page, TLB | macOS manages memory in pages of 16 KB. The TLB remembers where the recent pages are. If a page is not in it, the CPU does a *page-table walk*. |
| Out-of-order execution | The CPU does not wait idly for one load. It looks ahead and starts later instructions, as long as they do not need the missing value. |
| Instruction window | How far it can look ahead. It has room for a limited number of instructions. |
| Pointer chasing | The next address is inside the data that is still loading, so the CPU cannot look ahead. Linked lists cause this. |

The window explains two of the results below. If the memory waits of three cancels fit into it,
they overlap and cost about as much as one. If other instructions fill it, they happen one after
the other.

## Hardware and compiler

| | |
|---|---|
| Computer | Mac mini, M4 Pro: 8 performance and 4 efficiency cores, 24 GB |
| Caches, performance cores | L1 data 128 KB per core, L2 16 MB per 4 cores, lines of 128 bytes |
| System | macOS 26.6.2 (25G83), pages of 16 KB |
| Compiler | Apple clang 21.0.0, CMake 4.5.2, C++20 |
| Flags | `-O3 -DNDEBUG -g`. The machine code of the engine is identical without `-g` |
| Profilers | Xcode 27.3 (27C47) with `xctrace`, and `sample` |

The JSON files of the benchmarks list 64 KB and 4 MB as cache sizes. Those are the efficiency
cores.

## Method

| Tool | What it showed here |
|---|---|
| `sample`, Time Profiler | In which function the CPU is |
| CPU Counters | How long it waits for memory, L1 misses, TLB misses |
| Allocations | Which blocks the trade history and snapshots ask for |
| Cycles and instructions | More work, or more waiting? |
| Own experiments | What happens if exactly one thing changes |

- **Workload.** The books are built with the same random choices as in the Cancellation benchmark.
  Random orders were replaced first, on average three times each, as after a long time of trading.
- **What is timed.** Only the cancels, in batches of 1,000. Choosing orders, putting them back and
  checking happen outside.
- **Steps of a cancel.** `OrderBook` is private, so `MirrorBook` repeats its calls with the same
  public types and can stop after each step. Complete cancels take within about 10% of the engine.
- **Repetitions.** Tables show the median of 3 rounds. Layout, counters and profiler
  recordings ran once.
- **Counters were checked** with a chain of pointers through 256 MB. It gave 1.00 L1 misses and
  0.99 L1 TLB misses per step, as expected.

**Overhead that could not be avoided**

- Putting orders back changes the caches before the next batch. A cancel in batches of 20,000 is
  faster than in batches of 1,000: at 1,000,000 orders 279 instead of 422 ns (single runs).
- The counters need batches of 20,000. Compare them with each other, not with the times.
- The Mac was busier than during the benchmark baseline, so times are up to 34% higher. Run
  alternately, the original benchmark and `cancel_profile` gave overlapping results.

## Results: cancellation

1,000 price levels per side. **Measured:**

| Orders | 100K | 200K | 300K | 500K | 750K | 1M |
|---|---|---|---|---|---|---|
| ns per cancel | 64 | 110 | 170 | 286 | 349 | 374 |
| Spread of 3 rounds | 16% | 16% | 8% | 3% | 5% | 6% |
| Benchmark baseline, ns | 55 | 82 | 135 | 227 | 289 | 355 |
| Cycles | 283 | 467 | 723 | 1,277 | 1,550 | 1,685 |
| Instructions | 620 | 657 | 678 | 700 | 714 | 721 |
| Instructions per cycle | 2.2 | 1.4 | 0.9 | 0.5 | 0.5 | 0.4 |

### Where the CPU is

Share of the samples inside the cancels:

| | 100K | 1M | 1M, Time Profiler |
|---|---|---|---|
| Memory allocator | 57% | 40% | 37% |
| Taking the node out of the hash table | 23% | 25% | 27% |
| `PriceLevel::removeOrder` itself | 1% | 22% | 20% |
| `cancelOrder` itself, including the lookup | 19% | 12% | 16% |

This shows where the CPU *is held up*, but not what it would save to remove that code.

### Step by step

Each row does everything above it plus one more step. **Measured**, ns:

| Up to this step | 100K | 300K | 1M |
|---|---|---|---|
| Find the id in the hash table | 6 | 14 | 24 |
| Follow the iterator, read side and price | 8 | 21 | 34 |
| Take the node out of the hash table | 20 | 51 | 96 |
| Free that node | 38 | 109 | 229 |
| Take the order out of its list | 41 | 121 | 244 |
| Free the order | 58 | 182 | 408 |

At 1M the two frees add 133 and 165 ns, more than everything else together. A free is
only about 280 instructions, which should take far less than 100 ns.

### Why the frees are so expensive

The next experiment still finds the order and updates the level, but it does not free the two
nodes during the timed part. Instead of `erase`, it uses `extract` for the hash node and
`splice` for the list node, then does something else in the place of each free. Those calls
are not the same instructions as a normal cancel, so the "nothing" row is not the time of a
cancel that only skipped the allocator. **Measured:**

| In the place of each free | 100K | 1M | Instructions per cancel |
|---|---|---|---|
| Nothing | 25 ns | 126 ns | 142 |
| An atomic addition | 26 ns | 131 ns | 148 |
| A memory barrier | 25 ns | 129 ns | 144 |
| 50 simple instructions | 29 ns | 157 ns | 242 |
| 100 simple instructions | 38 ns | 226 ns | 342 |
| 250 simple instructions | 66 ns | 430 ns | 642 |
| The real free | 58 ns | 402 ns | 601 (100K), 700 (1M) |

The simple instructions use no memory and wait for nothing. Yet the same 2 x 250 of them cost
42 ns at 100K and 304 ns at 1M. So their cost is not their own work.

**Conclusion:** they fill the instruction window. Without them, the CPU works on several cancels at
once and their memory waits overlap. With them, or with a real free, the next cancel
does not fit into the window, so its waits only start later. My first idea, that a lock or barrier
inside the allocator stops the CPU, was tested and is wrong: the barrier row costs almost nothing.

### What the CPU waits for

Counters, batches of 20,000. **Measured:**

| Orders | 100K | 200K | 300K | 500K | 750K | 1M |
|---|---|---|---|---|---|---|
| Idle, oldest instruction waits for memory beyond L1 | 21% | 33% | 42% | 48% | 50% | 50% |
| Idle, another load waits | 16% | 26% | 30% | 30% | 28% | 30% |
| Executing instructions | 41% | 26% | 17% | 13% | 13% | 12% |
| L1 load misses per cancel | 21 | 23 | 27 | 29 | 27 | 30 |
| Page-table walks per cancel | 0.01 | 0.02 | 0.04 | 1.3 | 2.9 | 3.7 |

The number of L1 misses grows by less than half, while the time in the same recordings grows about
five times. So each miss takes longer. One wait on this Mac takes (**measured**):

| Size of the data | up to 128 KB | 256 KB to 4 MB | 16 MB | 32 MB | 64 MB | 256 MB |
|---|---|---|---|---|---|---|
| ns | 0.7 | 6 to 7 | 19 | 69 | 112 | 120 |

A book with 100K orders has 12 MB and mostly fits into the 16 MB L2. With 300K orders it has 37 MB,
with 1M 125 MB.

**Conclusion:** the slowdown between 100K and 500K orders is mostly the book outgrowing the L2 cache.

Before each group of 100 cancels, the caches were emptied, and then nothing or the data was
loaded again. Both rows only read memory that the book owns. **Measured**, ns:

| Loaded before | 100K | 300K | 500K | 750K | 1M |
|---|---|---|---|---|---|
| Nothing | 388 | 446 | 493 | 530 | 579 |
| The data | 103 | 122 | 129 | 134 | 135 |

With the data in the cache, a cancel at 1M is almost as fast as at 100K. This experiment does
not separate the TLB from the rest of the cache.

The TLB adds to the waiting from 500K orders. That share rests only on the page-table walk
counters: 0.01 walks per cancel at 100K, 1.3 at 500K, and 3.7 at 1M. An earlier "address
translations" row loaded pages by reading 8 KB away from a book object. That read was undefined
behaviour and has been removed, so those rows are withdrawn.

### Each suspect

| Suspect | Result | Evidence |
|---|---|---|
| Hash lookup | Small | 24 of 408 ns at 1M |
| Collisions, load factor | **Not the reason** | 1.28 comparisons per lookup at 100K, 1.12 at 1M. The longest bucket has 3 or 4 orders |
| `OrderEntry` and iterator | Small | About 10 ns at 1M |
| Taking the hash node out | Medium | About 62 ns at 1M. It also needs the nodes before and after |
| Taking the list node out | Small on its own | About 15 ns. The neighbours in the list are written |
| Freeing memory | **Largest** | 402 ns with a real free, 126 ns with `extract`/`splice` and no free |
| Price-level removal | **None here** | 0.00 to 0.16 levels removed per 1,000 cancels. With 25,000 levels: 218, and roughly 40 ns per cancel |
| Cache misses | **Main cause of the waiting** | Counters and cache experiment |
| TLB misses | Part of it from 500K | Only the counters: 3.7 page-table walks per cancel at 1M |

The steps overlap in the CPU, so these numbers do not add up exactly.

## Results: memory layout

**Measured**, bytes:

| Type | Size | Alignment | Padding |
|---|---|---|---|
| `Order` | 40 | 8 | 4 at the end, and 3 inside `optional<Price>` |
| `Trade` | 24 | 8 | 0 |
| `OrderEntry` | 16 | 8 | 0 |
| `PriceLevel` | 32 | 8 | 0 |
| `std::optional<Price>` | 8 | 4 | 3 |
| `OrderQueue` (`std::list`) | 24 | 8 | |
| `OrderIndex` (`unordered_map`) | 40, elements 24 | 8 | |
| `Bids` (`std::map`) | 24, elements 40 | 8 | |

| Memory per order | Estimated | Measured |
|---|---|---|
| List node: two pointers and the `Order` | 56 | 64 |
| Hash node: pointer, hash, id and `OrderEntry` | 40 | 48 |
| Hash buckets, 8 bytes each | 8 to 13 | 8.2 to 13.2 |
| Price levels | | 0.2 to 1.6 |
| **Total** | | **121 to 126** |

macOS rounds each block up to a multiple of 16. About two thirds of the memory is not the `Order`.

| After replacing random orders | 100K | 200K | 300K | 500K | 750K | 1M |
|---|---|---|---|---|---|---|
| Buckets | 102,877 | 205,759 | 411,527 | 823,117 | 823,117 | 1,646,237 |
| Load factor | 0.97 | 0.97 | 0.73 | 0.61 | 0.91 | 0.61 |
| Comparisons per lookup | 1.28 | 1.28 | 1.16 | 1.12 | 1.25 | 1.12 |
| Median distance to the next order of the level | 4 to 7 MB | 7 MB | 9 MB | 15 MB | 20 MB | 27 MB |

The next order of a level is almost never on the same cache line (0.0%) and rarely on the same page
(0.4 to 0.7%).

**How this affects a cancel.** One cancel uses about 6 different cache lines on almost 6 different
pages, plus the hash bucket: its own two nodes and their neighbours. In a small book they are
in the L2 cache. In a large one, most have to come from main memory, and their pages are no longer
in the TLB. The nodes are small, but because each one is alone, 128 bytes are loaded for 40 to 64.

## Results: snapshots

`getSnapshot()` copies every order of every level into a vector. The three books hold exactly the
same orders in the same sequence. Only the position in memory differs, because the orders were
added in a different sequence. **Measured**, µs for 100,000 orders:

| Levels per side | 50 | 250 | 1,000 | 5,000 | 25,000 |
|---|---|---|---|---|---|
| Orders per level | 1,000 | 200 | 50 | 10 | 2 |
| Added in random sequence | 1,499 | 1,044 | 871 | 536 | 725 |
| Added round-robin | 1,512 | 1,199 | 717 | 243 | 324 |
| Added level by level | 337 | 308 | 256 | 254 | 320 |

With level-by-level insertion, more levels hardly help. So the levels themselves are not faster:
the effect needs scattered orders. Two experiments with the random book show why:

| Levels per side | 50 | 250 | 1,000 | 5,000 | 25,000 |
|---|---|---|---|---|---|
| Only walk through the lists | 715 | 783 | 257 | 99 | 105 |
| The same, but start a list only after the one before | 719 | 785 | 757 | 773 | 898 |

**Conclusion.** Inside one list, the CPU must wait for each order to learn where the next one is.
Different lists do not depend on each other. When lists are short, the start of the next
ones fits into the instruction window, and several waits overlap. Forbidding this removes the whole
advantage.

| Other suspects | Result |
|---|---|
| Vector reallocation | Not the reason. It gets *more* expensive with more levels. Copying from one block costs 149 µs at 50 and 224 µs at 25,000 levels, or 89 and 155 µs with reserved memory |
| Allocations | Only 14 to 32 per snapshot, also more with more levels |
| Page faults | 0 to 5 per snapshot |
| Traversal | libc++ walks each list twice: once to count the orders, once to copy them |

The CPU waits for memory in 60% of the cycles with the random book, 41% with round-robin and 11%
level by level (1,000 levels).

**Large books are much more sensitive.** With 1,000,000 orders and 1,000 levels, a snapshot takes
97 ms (random), 19 ms (round-robin) or 4.7 ms (level by level). A list has 500 orders here, so
hardly anything overlaps: walking alone takes 91 ns per order, close to one full memory wait.

## Results: trade history

`recordTrades` adds to a `std::vector`. When it is full, it gets a block twice as large, copies
everything and frees the old block. **Measured** for one order that causes this:

| New size, MB | 1.6 | 3.1 | 6.3 | 12.6 | 25.2 | 50.3 | 100.7 | 201.3 |
|---|---|---|---|---|---|---|---|---|
| Time of that order, µs | 43 | 81 | 159 | 332 | 675 | 1,735 | 2,952 | 6,397 |

The 50.3 MB value varied by 119% between rounds. A normal order takes about 42 ns.

Allocations shows one block per doubling: 18 blocks from 1.5 KB to 192 MiB for 5,000,000 trades. At
the end, 201 MB is reserved for 120 MB of trades.

**What the 6.4 ms are:**

| Part | Time |
|---|---|
| Getting the block from the allocator | 5 µs |
| Freeing the old block | 1 µs |
| Copying 100.7 MB, when the pages were used before | 2.1 ms |
| The rest: first use of 6,146 new pages | about 4.3 ms |

`malloc` only reserves addresses. macOS provides a page when it is first written (a *page fault*),
which takes about 0.7 µs. The 4.3 ms is the difference between two runs, not a direct measurement.

**It also explains p99.9.** The new block is only half full. Every 683rd trade starts a new page,
and that order takes 833 ns (median) instead of 42 ns. With pages used beforehand it takes 83 ns.

## Bottlenecks, ranked

By time that could be saved at most, not by how easy it is.

| | Bottleneck | Measured impact | How often |
|---|---|---|---|
| 1 | Freeing nodes during a cancel | 402 ns with a real free, 126 ns with `extract`/`splice` and no free, at 1M | Every cancel |
| 2 | Scattered orders in snapshots | 97 instead of 4.7 ms at 1M, 871 instead of 256 µs at 100K | Every snapshot |
| 3 | Scattered nodes in a cancel | 579 ns with empty caches, 135 ns with the data loaded, at 1M | Every cancel in a large book |
| 4 | Growing trade history | Up to 6.4 ms for one order, and 0.8 µs for each new page | Once per doubling, every 683 trades |
| 5 | Growing vectors in snapshots | About 55 of 871 µs at 1,000 levels | Every snapshot |
| 6 | Price-level removal | None at 1,000 levels, roughly 40 ns at 25,000 | Only when levels become empty |

1 and 3 overlap and cannot be added: the frees are expensive *because* the nodes are scattered.
For the worst single delay, 4 is first.

## Not confirmed

- **L2 misses.** Apple offers no counter for them on this chip. That the waits come from
  beyond L2 follows from the size of the book and the measured waiting times.
- **Instruction window.** No counter shows how full it is. It is the explanation that fits all rows
  of the experiment.
- **Exact share of the TLB at 1M.** The share rests only on the page-table walk counters:
  3.7 walks per cancel. One walk on this Mac is about 9 ns in the latency experiment, so about
  33 ns if the walks do not overlap. The cache experiment no longer estimates a TLB share.
- **Why larger batches are faster.** Instructions fall too, from 767 to 592 per cancel. Perhaps the
  allocator works differently after many frees in a row.
- **Snapshots are slower with 25,000 than with 5,000 levels.** Probably more work per level.
- **Round-robin with 1,000,000 orders:** only walking (68 ms) is slower than the complete snapshot
  (19 ms). No explanation yet.
- **The benchmark switches between 1.0 and 1.4 ms** for snapshots of 100,000 orders. Not examined.

## Recommended experiments

None of these is implemented. Change one at a time, and compare with this baseline.

| | Experiment | Expected effect | Complexity | Trade-offs |
|---|---|---|---|---|
| A | Reuse nodes through a free list or pool | 402 ns against 126 ns at 1M shows room for improvement. It is not a promise of a 3.2x gain: the 126 ns row uses `extract` and `splice`, and a pool still costs instructions | Low to medium. A `std::pmr` pool changes only the container types, but may not be short enough. An own allocator is more work | Memory stays reserved after a peak. Pool and book must live equally long |
| B | `reserve` in `getSnapshot` | About 55 µs at 100K orders | Low | Count the orders by adding `level.orders.size()` over the price levels. `std::list::size()` is O(1), so 1,000,000 orders on 1,000 levels need 1,000 visits. Benchmark that count before adding any stored counters |
| C | Trade history in blocks of fixed size | No copying, so no 6.4 ms delay. New pages remain | Medium | `getTrades()` returns a vector today, so the interface changes |
| D | Reserve the history and use its pages at the start | Removes both delays up to that size | Low | Uses the memory immediately, and moves the time to the start. Needs a maximum |
| E | One node for index and order (intrusive list) | One free and fewer cache lines per cancel | High | Own list and hash code. Mistakes with pointers are easy, so the sanitizer tests matter |
| F | Flat hash table, or an array indexed by id | No hash nodes: one free less | Medium | Flat tables move elements when they grow, which causes delays. An array needs dense ids |
| G | Orders of one level stored together | Snapshots: towards the 4.7 ms of the level-by-level book | High | Cancels leave gaps that have to be cleaned up, and iterators no longer stay valid |
| H | Smaller nodes: 32-bit positions instead of pointers | More of the book fits into the cache | High | At most about 4 billion orders. Needs a pool (A) first |

**Suggested sequence:** B and D first, because they are small and easy to check. Then A, which has the
largest measured potential and prepares E and H. The table under "Why the frees are so
expensive" gives a target for A: the code that replaces a free should stay well below 50
instructions.

## Reproduce

Close other programs first. Xcode is only needed for the lines marked with it.

```bash
./profiling/build.sh

# Everything above except the profiler shares. About 15 minutes, needs Xcode for the counters
./profiling/run_experiments.sh
python3 profiling/report.py profiling/results/<directory>

# One part at a time
./profiling/run_experiments.sh cancel      # time, cycles and instructions
./profiling/run_experiments.sh steps       # steps, frees, cache experiment
./profiling/run_experiments.sh latency     # waiting times of the memory
./profiling/run_experiments.sh layout      # sizes, hash table, distances
./profiling/run_experiments.sh snapshot
./profiling/run_experiments.sh history
./profiling/run_experiments.sh counters    # Xcode

# Where the CPU is
./profiling/sample.sh cancel 1000000
./profiling/sample.sh snapshot 100000 1000 random
./profiling/sample.sh history
./profiling/record_trace.sh time cancel 1000000       # Xcode
./profiling/record_trace.sh allocations history       # Xcode

# Batch size: 100, 1000, 5000 or 20000 cancels
build/profiling/profiling/cancel_profile 1000000 1000 3 20000
```

The numbers of this document are in
[`profiling/results/2026-12-28_2137_ac6801b/`](../../profiling/results/2026-12-28_2137_ac6801b/).
`tables.md` has all depths and the spread. The "address translations" rows in that folder came
from the removed unsafe read and are withdrawn. How to open and read the recordings is explained
in [`profiling/README.md`](../../profiling/README.md).

**Limits.** One Mac, one compiler, three rounds. Differences below about 20% are not safe, because
that is how far some rounds were apart. Before claiming an improvement, run the old and the new
version alternately several times.
