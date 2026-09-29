### Environment

Raw: `env.txt`. **Not a Linux x86-64 headline run** unless the lines below say so.

```
date_utc: 2026-09-29T11:02:54Z
commit: 2637ef97f20ca7ae5aa21f894bebd63cab5f3112
tree: clean
uname: Darwin 24.6.0 arm64
cpu: Apple M3
logical_cpus: 8
memory_bytes: 17179869184
power: Now drawing from 'Battery Power'
pinned_cpu: none
compiler: Apple clang version 17.0.0 (clang-1700.6.3.2)
cmake: cmake version 4.4.3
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
| add-heavy | 38.8 | 1.2% | 46.4 | 0.2% | 1.20 |
| cancel-heavy | 48.1 | 0.7% | 60.8 | 0.5% | 1.26 |
| sweep-heavy | 37.5 | 2.5% | 39.8 | 1.1% | 1.06 |
| wide-book | 29.5 | 1.2% | 37.7 | 0.3% | 1.28 |
| **geometric mean of ratio** | | | | | **1.20** |

### Sensitivity to the length of the replayed segment (million commands/second, median)

Raw: `gbench_long_segment.json`. A 10x longer measured segment (1 000 000 commands, 3 repetitions) checks whether the default run is inflated by replaying the same short sequence.

| engine | workload | default segment | 10x longer segment | ratio long / default |
|---|---|---:|---:|---:|
| ladder | add-heavy | 46.4 | 43.0 | 0.92 |
| ladder | cancel-heavy | 60.8 | 56.5 | 0.93 |
| sorted_vector | add-heavy | 38.8 | 36.4 | 0.94 |
| sorted_vector | cancel-heavy | 48.1 | 43.2 | 0.90 |

### Per-command latency (ns, all command types)

Raw: `latency.txt`. Clock: steady_clock; back-to-back `now()` pair overhead p50 = 0 ns, smallest observable clock step = 41 ns. Values are quantised to that step and include the clock overhead; percentiles are bucket upper bounds (<= 1.6% error above 128 ns).

| workload | engine | n | mean | p50 | p99 | p99.9 | max |
|---|---|---:|---:|---:|---:|---:|---:|
| add-heavy | sorted_vector | 2000000 | 25.9 | 41 | 84 | 125 | 10334 |
| add-heavy | ladder | 2000000 | 22.5 | 41 | 83 | 125 | 9083 |
| cancel-heavy | sorted_vector | 2000000 | 21.4 | 41 | 42 | 84 | 9167 |
| cancel-heavy | ladder | 2000000 | 18.8 | 0 | 42 | 84 | 8958 |
| sweep-heavy | sorted_vector | 2000000 | 25.9 | 41 | 84 | 125 | 8791 |
| sweep-heavy | ladder | 2000000 | 24.6 | 41 | 84 | 167 | 7500 |
| wide-book | sorted_vector | 2000000 | 32.8 | 41 | 84 | 167 | 10750 |
| wide-book | ladder | 2000000 | 25.6 | 41 | 84 | 125 | 7208 |

### Mean latency per command type (ns)

| workload | engine | New | Cancel | Replace |
|---|---|---:|---:|---:|
| add-heavy | sorted_vector | 21.1 | 24.7 | 41.2 |
| add-heavy | ladder | 21.7 | 18.9 | 31.3 |
| cancel-heavy | sorted_vector | 19.5 | 21.3 | 34.3 |
| cancel-heavy | ladder | 19.7 | 16.6 | 24.3 |
| sweep-heavy | sorted_vector | 22.4 | 29.9 | 46.3 |
| sweep-heavy | ladder | 24.5 | 19.6 | 28.6 |
| wide-book | sorted_vector | 26.3 | 31.3 | 53.2 |
| wide-book | ladder | 24.4 | 21.3 | 36.4 |

### Decision-rule inputs (computed)

- geometric mean of ladder/sorted_vector throughput ratio: 1.197
- smallest / largest per-workload ratio: 1.062 / 1.279
- ladder faster in 4 of 4 workloads

