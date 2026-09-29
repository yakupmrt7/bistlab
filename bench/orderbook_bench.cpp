// Google Benchmark: throughput of each fast engine (level-store design) on each workload.
// Every iteration restores a copy of the warmed-up engine (a memcpy-sized cost, no allocation)
// and replays the measured command segment. items_per_second = commands per second.

#include <benchmark/benchmark.h>

#include <memory>
#include <string>
#include <vector>

#include "bistlab/matching/fast_engine.hpp"
#include "workload.hpp"

namespace {

using namespace bistlab;  // NOLINT(google-build-using-namespace)

template <class Engine>
void BM_Replay(benchmark::State& state, const bench::Workload* w) {
    Engine warm(w->config);
    bench::CountingSink warm_sink;
    for (const matching::Command& c : w->warmup)
        warm.process(c, warm_sink);

    Engine engine = warm;
    bench::CountingSink sink;
    for (auto _ : state) {
        engine = warm;
        sink = bench::CountingSink{};
        for (const matching::Command& c : w->measured)
            engine.process(c, sink);
        benchmark::DoNotOptimize(sink);
    }
    state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) *
                            static_cast<std::int64_t>(w->measured.size()));
    state.counters["events_per_cmd"] =
        static_cast<double>(sink.events) / static_cast<double>(w->measured.size());
}

}  // namespace

int main(int argc, char** argv) {
    benchmark::Initialize(&argc, argv);
    static const std::vector<bench::Workload> workloads = bench::make_all_workloads();
    for (const bench::Workload& w : workloads) {
        benchmark::RegisterBenchmark(
            "replay/" + std::string(matching::SortedVectorEngine::kName) + "/" + w.name,
            BM_Replay<matching::SortedVectorEngine>, &w)
            ->Unit(benchmark::kMillisecond);
        benchmark::RegisterBenchmark(
            "replay/" + std::string(matching::LadderEngine::kName) + "/" + w.name,
            BM_Replay<matching::LadderEngine>, &w)
            ->Unit(benchmark::kMillisecond);
    }
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return 0;
}
