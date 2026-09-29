// Per-command latency distributions for each engine and workload.
//
// Method: for every repetition, restore a copy of the warmed-up engine (untimed), then time each
// process() call individually with std::chrono::steady_clock and record it in a LatencyHistogram
// (log-linear, full distribution). The clock's own cost and granularity are measured first and
// printed: on a coarse clock (e.g. Apple Silicon's 24 MHz counter) small latencies are
// quantised, so treat the numbers accordingly. Nothing is pinned or tuned here; the driver
// script records the environment. Coordinated omission does not apply: this is a closed-loop,
// single-threaded replay measuring service time per command, not a rate-driven load test.
//
//   bistlab_latency [--repeats N]
// Output: human-readable lines plus machine-readable "RESULT" lines for the summarizer.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "bistlab/core/latency_histogram.hpp"
#include "bistlab/matching/fast_engine.hpp"
#include "workload.hpp"

namespace {

using namespace bistlab;  // NOLINT(google-build-using-namespace)
using Clock = std::chrono::steady_clock;

std::uint64_t ns_between(Clock::time_point a, Clock::time_point b) {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count());
}

void report_clock() {
    // Cost of a back-to-back pair of now() calls.
    LatencyHistogram overhead;
    for (int i = 0; i < 2'000'000; ++i) {
        const auto t0 = Clock::now();
        const auto t1 = Clock::now();
        overhead.record(ns_between(t0, t1));
    }
    // Smallest observable step of the clock.
    std::uint64_t min_step = ~0ULL;
    auto prev = Clock::now();
    for (int changes = 0; changes < 2000;) {
        const auto now = Clock::now();
        if (now != prev) {
            min_step = std::min(min_step, ns_between(prev, now));
            prev = now;
            ++changes;
        }
    }
    std::cout << "clock: std::chrono::steady_clock, is_steady=" << Clock::is_steady
              << ", tick period=" << Clock::period::num << "/" << Clock::period::den << " s\n";
    std::cout << "clock overhead (back-to-back now() pair, ns): p50=" << overhead.percentile(50)
              << " p99=" << overhead.percentile(99) << " max=" << overhead.max() << "\n";
    std::cout << "clock smallest observed step (ns): " << min_step << "\n";
    std::cout << "RESULT\tclock\toverhead_p50_ns\t" << overhead.percentile(50) << "\n";
    std::cout << "RESULT\tclock\tmin_step_ns\t" << min_step << "\n";
}

constexpr std::array<const char*, 4> kOps = {"New", "Cancel", "Replace", "All"};

template <class Engine>
void measure(const bench::Workload& w, int repeats) {
    Engine warm(w.config);
    bench::CountingSink warm_sink;
    for (const matching::Command& c : w.warmup)
        warm.process(c, warm_sink);

    std::array<LatencyHistogram, 4> hist;
    Engine engine = warm;
    bench::CountingSink sink;
    for (int r = 0; r < repeats; ++r) {
        engine = warm;  // untimed
        for (const matching::Command& c : w.measured) {
            const auto t0 = Clock::now();
            engine.process(c, sink);
            const auto t1 = Clock::now();
            const std::uint64_t ns = ns_between(t0, t1);
            hist[static_cast<std::size_t>(c.type)].record(ns);
            hist[3].record(ns);
        }
    }
    std::cout << "checksum(events)=" << sink.events << "\n";  // keeps the replay observable

    for (std::size_t i = 0; i < hist.size(); ++i) {
        const LatencyHistogram& h = hist[i];
        std::cout << std::left << std::setw(14) << Engine::kName << std::setw(14) << w.name
                  << std::setw(8) << kOps[i] << std::right << " n=" << std::setw(9) << h.count()
                  << " mean=" << std::fixed << std::setprecision(1) << std::setw(8) << h.mean()
                  << " p50=" << std::setw(6) << h.percentile(50) << " p99=" << std::setw(7)
                  << h.percentile(99) << " p99.9=" << std::setw(8) << h.percentile(99.9)
                  << " max=" << std::setw(9) << h.max() << "  (ns)\n";
        std::cout << "RESULT\t" << Engine::kName << "\t" << w.name << "\t" << kOps[i] << "\t"
                  << h.count() << "\t" << std::fixed << std::setprecision(1) << h.mean() << "\t"
                  << h.percentile(50) << "\t" << h.percentile(99) << "\t" << h.percentile(99.9)
                  << "\t" << h.max() << "\n";
    }
}

int run(int argc, char** argv) {
    int repeats = 20;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--repeats") == 0 && i + 1 < argc) {
            repeats = static_cast<int>(std::strtol(argv[++i], nullptr, 10));
        } else {
            std::cerr << "usage: " << argv[0] << " [--repeats N]\n";
            return 2;
        }
    }

    std::cout << "bistlab_latency: repeats=" << repeats << "\n";
    report_clock();

    const std::vector<bench::Workload> workloads = bench::make_all_workloads();
    for (const bench::Workload& w : workloads) {
        const bench::WorkloadStats& s = w.stats;
        std::cout << "\nworkload " << w.name << ": warmup=" << w.warmup.size()
                  << " measured=" << w.measured.size() << " new=" << s.new_orders
                  << " cancel=" << s.cancels << " replace=" << s.replaces << " events=" << s.events
                  << " trades=" << s.trades << " rejects=" << s.rejects
                  << " | book after warmup: resting=" << s.resting_after_warmup
                  << " bid_levels=" << s.bid_levels_after_warmup
                  << " ask_levels=" << s.ask_levels_after_warmup
                  << " max_open_orders=" << w.config.max_open_orders << "\n";
        std::cout << "RESULT\tworkload\t" << w.name << "\t" << w.measured.size() << "\t"
                  << s.new_orders << "\t" << s.cancels << "\t" << s.replaces << "\t" << s.trades
                  << "\t" << s.rejects << "\t" << s.resting_after_warmup << "\t"
                  << s.bid_levels_after_warmup << "\t" << s.ask_levels_after_warmup << "\n";
        measure<matching::SortedVectorEngine>(w, repeats);
        measure<matching::LadderEngine>(w, repeats);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "fatal: " << e.what() << '\n';
        return 3;
    }
}
