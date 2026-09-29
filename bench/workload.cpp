#include "workload.hpp"

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>

#include "bistlab/matching/fast_engine.hpp"

namespace bistlab::bench {

namespace {

std::uint64_t env_u64(const char* name, std::uint64_t fallback) {
    const char* v = std::getenv(name);
    return v != nullptr ? std::strtoull(v, nullptr, 10) : fallback;
}

}  // namespace

Workload make_workload(const testing::GeneratorProfile& profile, std::uint64_t warmup_commands,
                       std::uint64_t measured_commands, std::uint64_t seed) {
    Workload w{std::strncmp(profile.name, "bench-", 6) == 0 ? profile.name + 6 : profile.name,
               &profile,
               testing::fuzz_config(profile),
               {},
               {},
               {}};

    const std::vector<matching::Command> all =
        testing::generate_stream(profile, seed, warmup_commands + measured_commands);
    w.warmup.assign(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(warmup_commands));
    w.measured.assign(all.begin() + static_cast<std::ptrdiff_t>(warmup_commands), all.end());

    // Derive descriptive statistics with the (verified-equal) ladder engine.
    matching::LadderEngine engine(w.config);
    CountingSink discard;
    for (const matching::Command& c : w.warmup)
        engine.process(c, discard);
    const matching::BookSnapshot snap = engine.snapshot();
    w.stats.resting_after_warmup = engine.resting_count();
    w.stats.bid_levels_after_warmup = snap.bids.size();
    w.stats.ask_levels_after_warmup = snap.asks.size();

    for (const matching::Command& c : w.measured) {
        switch (c.type) {
            case matching::CommandType::New:
                ++w.stats.new_orders;
                break;
            case matching::CommandType::Cancel:
                ++w.stats.cancels;
                break;
            case matching::CommandType::Replace:
                ++w.stats.replaces;
                break;
        }
        engine.process(c, [&](const matching::Event& e) {
            ++w.stats.events;
            if (e.type == matching::EventType::Trade)
                ++w.stats.trades;
            if (e.type == matching::EventType::Rejected)
                ++w.stats.rejects;
        });
    }

    // Guards for the claims made about these workloads (docs/design/orderbook.md): no invalid
    // commands, and a non-empty book to operate on.
    if (w.stats.rejects != 0 || w.stats.resting_after_warmup == 0) {
        throw std::runtime_error("degenerate benchmark workload '" + w.name + "': rejects=" +
                                 std::to_string(w.stats.rejects) + " resting_after_warmup=" +
                                 std::to_string(w.stats.resting_after_warmup));
    }
    return w;
}

std::vector<Workload> make_all_workloads() {
    const std::uint64_t warmup = env_u64("BISTLAB_BENCH_WARMUP", 30'000);
    const std::uint64_t measured = env_u64("BISTLAB_BENCH_COMMANDS", 100'000);
    std::vector<Workload> out;
    for (const testing::GeneratorProfile& p : testing::bench_profiles()) {
        out.push_back(make_workload(p, warmup, measured, kWorkloadSeed));
    }
    return out;
}

}  // namespace bistlab::bench
