#!/usr/bin/env bash
# Reproduces every number in docs/design/orderbook.md.
#
#   bench/run_orderbook.sh [results_dir]
#
# Builds the release preset, records the environment, runs
#   - bistlab_bench   (Google Benchmark: commands/second, 5 repetitions, JSON), plus a 10x longer
#                     segment on two workloads as a sensitivity check
#   - bistlab_latency (per-command latency histograms, 20 repetitions)
# into results_dir (default docs/results/orderbook/<os>-<arch>) and then regenerates summary.md and
# the results block of docs/design/orderbook.md from those raw files (this run becomes the primary
# tables; to show a second run too, call bench/summarize_orderbook.py <primary> [<secondary>...]).
#
# Run it from a clean, committed tree: the recorded commit hash must identify the code measured.
# For headline numbers use a Linux x86-64 machine; set BENCH_CPU=<n> to pin with taskset there.
set -euo pipefail
cd "$(dirname "$0")/.."

label="$(uname -s | tr '[:upper:]' '[:lower:]')-$(uname -m)"
out="${1:-docs/results/orderbook/$label}"
mkdir -p "$out"

cmake --preset release >/dev/null
cmake --build --preset release --target bistlab_bench bistlab_latency

bin=build/release/bench
pin=()
if [[ -n "${BENCH_CPU:-}" ]] && command -v taskset >/dev/null; then
  pin=(taskset -c "$BENCH_CPU")
fi

{
  echo "date_utc: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "commit: $(git rev-parse HEAD)"
  # Ignore results/docs so re-running after generating them does not read as "dirty".
  if [[ -n "$(git status --porcelain -- . ':!docs')" ]]; then echo "tree: DIRTY (uncommitted code changes)"; else echo "tree: clean"; fi
  echo "uname: $(uname -srm)"
  case "$(uname -s)" in
    Darwin)
      echo "cpu: $(sysctl -n machdep.cpu.brand_string)"
      echo "logical_cpus: $(sysctl -n hw.ncpu)"
      echo "memory_bytes: $(sysctl -n hw.memsize)"
      echo "power: $(pmset -g batt 2>/dev/null | head -1 || true)"
      ;;
    Linux)
      echo "cpu: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ //')"
      echo "logical_cpus: $(nproc)"
      echo "memory_kb: $(grep MemTotal /proc/meminfo | awk '{print $2}')"
      echo "governor: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo unknown)"
      echo "instance_type: ${INSTANCE_TYPE:-unspecified (set INSTANCE_TYPE=... when running on a cloud VM)}"
      ;;
  esac
  echo "pinned_cpu: ${BENCH_CPU:-none}"
  echo "compiler: $(c++ --version | head -1)"
  echo "cmake: $(cmake --version | head -1)"
  echo "build_flags: $(grep -E '^CMAKE_CXX_FLAGS_RELWITHDEBINFO:' build/release/CMakeCache.txt | cut -d= -f2-) -std=c++20 (no -march=native)"
  echo "bench_commands: ${BISTLAB_BENCH_COMMANDS:-100000 (default)}"
  echo "bench_warmup: ${BISTLAB_BENCH_WARMUP:-30000 (default)}"
} > "$out/env.txt"

echo "== throughput (Google Benchmark) =="
${pin[@]+"${pin[@]}"} "$bin/bistlab_bench" \
  --benchmark_repetitions=5 --benchmark_min_time=0.5s \
  --benchmark_out="$out/gbench.json" --benchmark_out_format=json \
  | tee "$out/gbench.console.txt"

echo "== sensitivity: 10x longer measured segment (add-heavy, cancel-heavy) =="
BISTLAB_BENCH_COMMANDS=1000000 ${pin[@]+"${pin[@]}"} "$bin/bistlab_bench" \
  --benchmark_repetitions=3 --benchmark_min_time=0.5s \
  --benchmark_filter='(add|cancel)-heavy' \
  --benchmark_out="$out/gbench_long_segment.json" --benchmark_out_format=json \
  | tee "$out/gbench_long_segment.console.txt"

echo "== latency histograms =="
${pin[@]+"${pin[@]}"} "$bin/bistlab_latency" --repeats 20 | tee "$out/latency.txt"

python3 bench/summarize_orderbook.py "$out"
echo "results written to $out"
