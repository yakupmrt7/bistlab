#pragma once

// Benchmark workloads: deterministic command streams (see bench profiles in
// bistlab/testing/command_generator.hpp) split into a warm-up prefix, which builds the book up
// to its steady depth, and a measured segment that every benchmark replays from a copy of the
// warmed-up engine state.

#include <cstdint>
#include <string>
#include <vector>

#include "bistlab/matching/types.hpp"
#include "bistlab/testing/command_generator.hpp"

namespace bistlab::bench {

// Sink that only counts, so its cost is negligible and events cannot be optimised away.
struct CountingSink {
    std::uint64_t events = 0;
    std::uint64_t trades = 0;
    void operator()(const matching::Event& e) {
        ++events;
        trades += e.type == matching::EventType::Trade ? 1U : 0U;
    }
};

struct WorkloadStats {
    std::uint64_t new_orders = 0;
    std::uint64_t cancels = 0;
    std::uint64_t replaces = 0;
    std::uint64_t events = 0;
    std::uint64_t trades = 0;
    std::uint64_t rejects = 0;
    std::size_t resting_after_warmup = 0;
    std::size_t bid_levels_after_warmup = 0;
    std::size_t ask_levels_after_warmup = 0;
};

struct Workload {
    std::string name;  // profile name without the "bench-" prefix
    const testing::GeneratorProfile* profile = nullptr;
    matching::BookConfig config;
    std::vector<matching::Command> warmup;
    std::vector<matching::Command> measured;
    WorkloadStats stats;  // measured segment counts + book shape after warm-up
};

Workload make_workload(const testing::GeneratorProfile& profile, std::uint64_t warmup_commands,
                       std::uint64_t measured_commands, std::uint64_t seed);

// All benchmark profiles. Sizes come from BISTLAB_BENCH_WARMUP / BISTLAB_BENCH_COMMANDS
// (defaults 30000 / 100000); the seed is fixed so runs are comparable.
std::vector<Workload> make_all_workloads();

inline constexpr std::uint64_t kWorkloadSeed = 20240102;

}  // namespace bistlab::bench
