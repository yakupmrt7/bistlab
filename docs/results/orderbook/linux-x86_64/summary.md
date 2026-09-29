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

