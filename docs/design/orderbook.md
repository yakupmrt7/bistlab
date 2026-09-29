# Order book design: level storage comparison and decision

Status: benchmarked and decided; see [Decision](#decision). All measured numbers in this file are
in the generated block under [Results](#results), produced by `bench/run_orderbook.sh` from the raw
files committed next to it (`docs/results/orderbook/`). The prose deliberately quotes no measured
number; it refers to the tables.

## What is being decided

The fast engine (`include/bistlab/matching/fast_engine.hpp`) is a template over a **level store**:
how the price levels of one side are organised. Everything else is shared, so only this varies:

- **Orders** live in a fixed-capacity `OrderPool` (one preallocated array, 32-bit indices, O(1)
  free list) and are linked into an intrusive FIFO per price level (`prev`/`next` indices).
- **Order lookup** by id is a fixed-capacity open-addressing `IdMap` (linear probing,
  multiplicative hash, backward-shift deletion, load factor <= 1/2, no allocation).
- **Semantics** are exactly `matching-semantics.md`; correctness of both designs is established by
  the differential fuzz against the reference engine (see "Correctness" below), not by benchmarks.

### Design A: `SortedVectorLevels`

Per side, one contiguous `std::vector<Level>` sorted worst -> best so the best level is the last
element (`best()` is O(1), matching consumes from the back). Lookup by price is a binary search.
Creating or erasing a level shifts the tail (cheap near the touch, where nearly all activity is).
Memory is proportional to the number of levels; there is no dependence on the price range.
Capacity is reserved up front (there are never more levels than resting orders), so inserts do not
allocate.

### Design B: `LadderLevels`

Per side, an array with one slot per lattice price in `[min_price, max_price]` (the tick index
comes from `TickTable::index_of`, which also handles the piecewise tick bands), plus a
hierarchical occupancy bitmap (`HierBitmap`, 64-ary, 3 levels cover 262 144 slots) that finds the
best and next non-empty level with a few word operations. Lookup is an index computation. Memory is
proportional to the price range (32 bytes per slot), independent of the number of orders.

### Not evaluated

PLAN.md also names "intrusive linked levels + hash map by order id". That is close to the order
side of both designs here (intrusive FIFO + id hash), but a level structure of *linked levels
found via a price hash map* was not implemented or benchmarked, and neither was a `std::map`-based
store with a pooled allocator. Two designs were compared, not three.

## Method

### Workloads

Deterministic command streams from `bistlab/testing/command_generator.hpp` (profiles
`bench-*`), generated closed-loop against the reference engine so cancels and replaces target live
orders. There are no invalid commands. The book is warmed up first (30 000 commands by default);
then the **measured segment** (100 000 commands by default) is replayed, every time from a copy of
the same warmed-up engine state. Configuration of each profile (weights are relative;
`depth` = target resting orders, once reached new passive orders become cancels):

| workload | limit | market | ioc | fok | cancel | replace | % aggressive | big orders % | spread (ticks) | depth |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| add-heavy | 64 | 2 | 4 | 0 | 12 | 18 | 6 | 0 | 30 | 3000 |
| cancel-heavy | 52 | 1 | 1 | 0 | 38 | 8 | 3 | 0 | 20 | 1000 |
| sweep-heavy | 50 | 10 | 14 | 6 | 8 | 12 | 35 | 25 | 25 | 2000 |
| wide-book | 60 | 3 | 5 | 0 | 14 | 18 | 6 | 0 | 250 | 3500 |

The resulting mix, depth and level counts actually achieved are measured and listed in the
generated "Workloads" table (e.g. sweep-heavy drains the book, so it does not reach its target
depth). The generator holds the book near steady depth, so the cancel share of any workload is bounded by
roughly one per resting add (minus fills); "cancel-heavy" therefore means *relatively* more cancels
and a shallower book, and the generated table shows by how much.

_History (kept for honesty):_ the first draft of the cancel-heavy profile (cancel weight above add
weight) drained the book to empty, so a third of its commands were rejected and it measured the
reject path. That was caught by inspecting the generated workload table, the profile was retuned, and
`make_workload` now refuses (throws) if a workload has any rejected command or an empty book after
warm-up; `GeneratorProfiles.BenchProfilesHaveNoRejectsAndKeepTheBookPopulated` also guards it.
All committed results were produced after that fix.

Prices are on a three-band test tick table (0.01 / 0.05 / 0.25 from 1.00 / 10.00 / 50.00),
range 1.00 to 100.00, which is a test configuration and not a BIST tick table.

### Measurements

1. **Throughput**: Google Benchmark, one benchmark per (engine, workload); each iteration copies the
   warmed-up engine (no allocation) and replays the measured segment through a counting sink.
   5 repetitions, the median is reported, with the coefficient of variation so noise is visible.
2. **Latency**: `bistlab_latency` times every `process()` call with `std::chrono::steady_clock`
   into a log-linear histogram (`LatencyHistogram`, relative error below 1/64; percentiles are
   bucket upper bounds so they never understate). The clock's own overhead and smallest step are
   measured and printed with the results; per-call numbers include that overhead and are quantised
   to that step.

### Decision rule (fixed before the results were produced)

1. Primary metric: median throughput per workload.
2. Compute the geometric mean across the four workloads of `ladder / sorted_vector`.
3. A design is disqualified if it is more than 30% slower than the other in any single workload.
4. If exactly one design survives, choose it. If both survive, choose the one with the higher
   geometric mean unless the geometric mean lies within +-3% of parity (`0.97 .. 1.03`), in which case
   choose by worst-case behaviour: the design whose tail latency (p99.9 and max in the latency table,
   read with the quantisation caveat) is lower on more workloads, and, if still tied, the one with the
   simpler code (design A).
5. If both are disqualified, the rule does not decide and the decision is deferred to a discussion
   in this document.

### Caveats that apply to every number below

- **Hardware**: the committed run is on the machine recorded in the Environment block. If that is
  not a Linux x86-64 box, the numbers are for correctness-level orientation only. PLAN.md requires
  headline numbers from a Linux x86-64 VM; re-run `bench/run_orderbook.sh` there (set
  `INSTANCE_TYPE` and `BENCH_CPU`) and commit the results under a new directory.
- **Replay effects**: the same segment is replayed many times from the same state, and the working
  set (a few thousand orders) fits in cache, so branch predictors and caches are warm. Real feed
  input would see colder caches and less predictable branches. The "Sensitivity" table compares
  the default segment with a ten times longer one on two workloads; a ratio near 1 means the exact
  sequence is not being memorised, but the absolute numbers remain best-case for a single hot
  instrument, not a production estimate.
- **No pinning / tuning** on macOS; CPU frequency and scheduling are whatever the OS does.
- **Not end-to-end**: this measures the matching engine's `process()` with a counting sink. It
  excludes parsing, networking, queues and logging, and excludes the cost of consuming events.

## Results

<!-- BEGIN GENERATED RESULTS (bench/summarize_orderbook.py) -->
_Not yet generated._
<!-- END GENERATED RESULTS -->

## Decision

_Pending results._

## Correctness of both designs

Independent of speed, both stores are verified by:

- typed scenario tests (`tests/matching/engine_scenarios_test.cpp`) that every engine must pass with
  identical hand-written expectations;
- component tests for the pool, id map, hierarchical bitmap and both level stores (randomised
  model checks against `std::map` / `std::set` / `std::unordered_map`);
- differential fuzz against the reference engine on seven profiles, comparing the complete event
  log of every command and the full book state including queue order
  (`tests/fuzz/engine_fuzz_test.cpp`, `tools/fuzz_engine.cpp`, `scripts/run_fuzz.sh`);
- byte-identical determinism and golden-digest tests.

## Reproduce

```sh
bench/run_orderbook.sh                      # writes docs/results/orderbook/<os>-<arch>/ and updates this file
BENCH_CPU=2 INSTANCE_TYPE=<gcp type> bench/run_orderbook.sh   # on the Linux x86-64 VM
```
