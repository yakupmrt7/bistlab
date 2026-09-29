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

- **Hardware**: two runs are committed. The **headline run is Linux x86-64** (a GCP `c2-standard-4` VM,
  Intel Xeon 3.1 GHz, gcc 13, pinned to one core with `taskset`); the **secondary run is an Apple M3
  laptop** (macOS arm64, Apple clang). The exact environment of each is in the generated blocks. The Linux
  run is a shared-host cloud VM, not bare metal: the CPU frequency governor is not visible from inside
  the guest, hyperthread siblings share the physical core, and the very large maxima in the latency
  table are almost certainly hypervisor/OS interference rather than engine behaviour. Absolute numbers
  are specific to that VM type and are not a statement about any other hardware.
- **Replay effects**: the same segment is replayed many times from the same state, and the working
  set (a few thousand orders) fits in cache, so branch predictors and caches are warm. Real feed
  input would see colder caches and less predictable branches. The "Sensitivity" table compares
  the default segment with a ten times longer one on two workloads; a ratio near 1 means the exact
  sequence is not being memorised, but the absolute numbers remain best-case for a single hot
  instrument, not a production estimate.
- **Tuning**: the Linux run pins the benchmark to one core but changes no other system setting (no
  isolated cores, no huge pages, no turbo control). The macOS run has no pinning at all.
- **Not end-to-end**: this measures the matching engine's `process()` with a counting sink. It
  excludes parsing, networking, queues and logging, and excludes the cost of consuming events.

## Results

<!-- BEGIN GENERATED RESULTS (bench/summarize_orderbook.py) -->
_Primary tables generated from `docs/results/orderbook/linux-x86_64/` by `bench/summarize_orderbook.py`; do not edit by hand._

### Environment

Raw: `env.txt`. **Not a Linux x86-64 headline run** unless the lines below say so.

```
date_utc: 2026-09-29T13:25:22Z
commit: 6f87e09c4dde791a4ec27805e3d0af07136688fc
tree: clean
uname: Linux 7.0.0-1011-gcp x86_64
cpu: Intel(R) Xeon(R) CPU @ 3.10GHz
logical_cpus: 4
memory_kb: 16369292
governor: unknown
instance_type: gcp-c2-standard-4
pinned_cpu: 2
compiler: c++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0
cmake: cmake version 3.28.3
build_flags: -O3 -g -DNDEBUG -std=c++20 (no -march=native)
bench_commands: 100000 (default)
bench_warmup: 30000 (default)
```

### Workloads (measured segment)

Derived from `latency.txt` (`RESULT workload` lines); the book columns describe the state after warm-up.

| workload | commands | new | cancel | replace | trades | rejects | resting orders | bid levels | ask levels |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| add-heavy | 100000 | 49510 | 32573 | 17917 | 11873 | 0 | 2996 | 32 | 36 |
| cancel-heavy | 100000 | 51014 | 40987 | 7999 | 8107 | 0 | 992 | 23 | 23 |
| sweep-heavy | 100000 | 79719 | 8164 | 12117 | 52892 | 0 | 813 | 29 | 52 |
| wide-book | 100000 | 49588 | 32208 | 18204 | 11382 | 0 | 3498 | 251 | 269 |

### Throughput (Google Benchmark, median of 5 repetitions, million commands/second)

Raw: `gbench.json` (all repetitions and aggregates), `gbench.console.txt`. `cv` is the coefficient of variation across repetitions.

| workload | sorted_vector | cv | ladder | cv | ladder / sorted_vector |
|---|---:|---:|---:|---:|---:|
| add-heavy | 14.2 | 0.1% | 16.1 | 0.1% | 1.14 |
| cancel-heavy | 17.5 | 0.3% | 19.4 | 0.4% | 1.11 |
| sweep-heavy | 16.9 | 0.1% | 15.9 | 0.2% | 0.94 |
| wide-book | 10.5 | 0.2% | 15.1 | 0.2% | 1.44 |
| **geometric mean of ratio** | | | | | **1.14** |

### Sensitivity to the length of the replayed segment (million commands/second, median)

Raw: `gbench_long_segment.json`. A 10x longer measured segment (1 000 000 commands, 3 repetitions) checks whether the default run is inflated by replaying the same short sequence.

| engine | workload | default segment | 10x longer segment | ratio long / default |
|---|---|---:|---:|---:|
| ladder | add-heavy | 16.1 | 16.4 | 1.02 |
| ladder | cancel-heavy | 19.4 | 19.6 | 1.01 |
| sorted_vector | add-heavy | 14.2 | 14.2 | 1.00 |
| sorted_vector | cancel-heavy | 17.5 | 17.6 | 1.01 |

### Per-command latency (ns, all command types)

Raw: `latency.txt`. Clock: steady_clock; back-to-back `now()` pair overhead p50 = 19 ns, smallest observable clock step = 20 ns. Values are quantised to that step and include the clock overhead; percentiles are bucket upper bounds (<= 1.6% error above 128 ns).

| workload | engine | n | mean | p50 | p99 | p99.9 | max |
|---|---|---:|---:|---:|---:|---:|---:|
| add-heavy | sorted_vector | 2000000 | 87.1 | 77 | 201 | 319 | 48726 |
| add-heavy | ladder | 2000000 | 83.8 | 76 | 193 | 315 | 52176 |
| cancel-heavy | sorted_vector | 2000000 | 73.9 | 69 | 157 | 303 | 34443 |
| cancel-heavy | ladder | 2000000 | 73.9 | 69 | 153 | 295 | 33240 |
| sweep-heavy | sorted_vector | 2000000 | 77.9 | 71 | 189 | 311 | 49633 |
| sweep-heavy | ladder | 2000000 | 82.7 | 74 | 205 | 327 | 52754 |
| wide-book | sorted_vector | 2000000 | 113.0 | 101 | 259 | 415 | 42886 |
| wide-book | ladder | 2000000 | 88.5 | 80 | 215 | 339 | 41633 |

### Mean latency per command type (ns)

| workload | engine | New | Cancel | Replace |
|---|---|---:|---:|---:|
| add-heavy | sorted_vector | 79.7 | 76.6 | 126.5 |
| add-heavy | ladder | 82.4 | 69.0 | 114.4 |
| cancel-heavy | sorted_vector | 74.5 | 65.6 | 112.7 |
| cancel-heavy | ladder | 79.2 | 61.4 | 104.5 |
| sweep-heavy | sorted_vector | 71.0 | 76.8 | 124.2 |
| sweep-heavy | ladder | 81.1 | 64.3 | 106.0 |
| wide-book | sorted_vector | 100.0 | 103.6 | 164.9 |
| wide-book | ladder | 87.5 | 72.4 | 119.8 |

### Decision-rule inputs (computed)

- geometric mean of ladder/sorted_vector throughput ratio: 1.143
- smallest / largest per-workload ratio: 0.940 / 1.441
- ladder faster in 3 of 4 workloads

### Secondary run: Apple M3 (Darwin 24.6.0 arm64)

Raw: `darwin-arm64/` (commit `2637ef9`, tree clean, compiler Apple clang version 17.0.0 (clang-1700.6.3.2), instance/pinning: n/a / none). Clock step there: 41 ns. Full tables: `darwin-arm64/summary.md`.

| workload | sorted_vector (M cmd/s) | ladder (M cmd/s) | ladder / sorted_vector |
|---|---:|---:|---:|
| add-heavy | 38.8 | 46.4 | 1.20 |
| cancel-heavy | 48.1 | 60.8 | 1.26 |
| sweep-heavy | 37.5 | 39.8 | 1.06 |
| wide-book | 29.5 | 37.7 | 1.28 |
| **geometric mean of ratio** | | | **1.20** |

<!-- END GENERATED RESULTS -->

## Decision

**Chosen: design B, `LadderLevels`** (array-indexed price ladder + hierarchical bitmap), exported as
`matching::DefaultEngine` in `fast_engine.hpp`.

The decision rule above is applied to the **Linux x86-64 headline run**:

1. Disqualification (rule step 3): on the wide-book workload the sorted vector is just over 30% slower
   than the ladder (its throughput is below 0.70 of the ladder's; the `ladder / sorted_vector` ratio in
   the table is above 1/0.70). The ladder's worst case is a few percent slower than the vector (sweep-heavy).
   So the sorted vector is disqualified and the ladder is not; exactly one design survives and is chosen.
2. The geometric mean of the throughput ratio also lies outside the +-3% parity band in the ladder's
   favour, so the same design would win on step 4 even without the disqualification, and the
   tail-latency tie-breaker is never reached. Repetition-to-repetition noise (the `cv` columns) is far
   smaller than the differences.

The macOS run, kept as a secondary result, points the same way and also selects the ladder. The two
runs agree on the overall ranking but not on every workload: on the sweep-heavy workload the ladder
is slightly ahead on the Mac and slightly behind on the Linux VM (see the two throughput tables), so
the per-workload ordering is hardware-dependent even though the aggregate is not. This is expected
for a comparison between a branchy binary search and an index computation plus bitmap lookup, whose
relative cost depends on the core (for example the ladder's index computation includes an integer
division by the tick size).

What the data does and does not say:

- The ladder's advantage is largest on the wide-book workload (hundreds of price levels), on both
  machines. That is the mechanism the design predicts: the sorted vector pays a binary search and a
  tail shift per level created or removed, the ladder pays a fixed index computation and a bitmap
  update. The mean per-command latency tables show the ladder faster on Cancel and Replace in every
  workload on both machines, and slower on New in most Linux workloads.
- Tail latency does **not** separate the designs. The Linux clock has a much finer step than the
  Mac's, but per-call timings still include the clock's own overhead, p99/p99.9 differ by amounts that go
  either way across workloads, and the maxima are single outliers of tens of microseconds on the shared
  VM. No claim about tail latency is made; that needs bare metal or an isolated core and a
  larger, repeated sample.
- The sensitivity table shows the throughput of the default run is essentially unchanged with a
  ten times longer replayed segment on the Linux run, so the default result is not an artefact of
  replaying a short sequence (on the Mac it was somewhat optimistic).
- Only these four synthetic workloads were measured, on one Linux VM type and one laptop. Other CPUs
  and real feeds could rank the designs differently.

Costs accepted with the ladder:

- **Memory scales with the price range, not the order count**: one 32-byte slot per lattice price per
  side. With the test range this is small; a wide range (small tick, large price span) needs
  rebasing or a different structure. Prices outside `[min_price, max_price]` are rejected by
  validation (`InvalidPrice`), which is part of the semantics for both designs, so both engines behave
  identically; but the range is a hard configuration input. `TODO(verify)`: BIST price limits and
  tick tables from the exchange documents decide what range is realistic.
- **Ladder operations require valid prices**: `index_of` has a precondition of an on-lattice price; the
  engine only calls it with validated prices.
- The sorted vector remains in the tree because the benchmarks and fuzz keep comparing the two and
  because it is the simpler design should the range assumption ever be dropped.

**Remaining follow-up**: a run on bare metal (or a dedicated, isolated core) before making any
tail-latency statement. If a future run flips the decision under the same rule, change the
`DefaultEngine` alias and update this section.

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
BENCH_CPU=2 INSTANCE_TYPE=<gcp type> bench/run_orderbook.sh   # on a Linux x86-64 VM
# then show the Linux run as primary and another run as secondary in this file:
python3 bench/summarize_orderbook.py docs/results/orderbook/linux-x86_64 docs/results/orderbook/darwin-arm64
```
