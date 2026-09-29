// Phase 0 smoke benchmark: exists only to prove Google Benchmark is wired up.
// Its numbers mean nothing and must never be quoted as results.
#include <benchmark/benchmark.h>

#include <cstdint>

static void BM_SmokeIncrement(benchmark::State& state) {
    std::uint64_t x = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(++x);
    }
}
BENCHMARK(BM_SmokeIncrement);
