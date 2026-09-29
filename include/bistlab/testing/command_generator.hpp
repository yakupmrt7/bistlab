#pragma once

// Closed-loop random command generator for fuzzing and benchmarks. It looks at the reference
// engine's current book to aim cancels/replaces at live orders and to place prices near the
// touch, so streams contain lots of crossing, sweeps, partial fills, self-trades, stale ids and
// deliberately invalid commands. Fully deterministic given (profile, config, seed).

#include <cstdint>
#include <span>
#include <vector>

#include "bistlab/matching/reference_engine.hpp"
#include "bistlab/matching/types.hpp"
#include "bistlab/testing/rng.hpp"

namespace bistlab::testing {

struct GeneratorProfile {
    const char* name;
    // Relative weights of command kinds.
    unsigned w_limit, w_market, w_ioc, w_fok, w_cancel, w_replace;
    unsigned pct_aggressive;        // % of new priced orders placed to cross the book
    unsigned pct_invalid;           // % of commands deliberately malformed / pointing at stale ids
    unsigned max_qty;               // typical quantity is uniform in [1, max_qty]
    unsigned pct_big_qty;           // % of orders with 2x..10x max_qty (multi-level sweeps)
    unsigned participants;          // distinct participant ids (few => many self-trades)
    unsigned spread_ticks;          // how far passive orders are spread from the touch
    std::uint32_t max_open_orders;  // book capacity used for this profile
    std::uint32_t target_depth;  // if non-zero, new Limit orders become cancels once this many rest
};

// The profiles the fuzz tests and fuzz tool iterate over.
std::span<const GeneratorProfile> fuzz_profiles();
// Benchmark workload profiles: no invalid commands, book depth held near `target_depth`.
std::span<const GeneratorProfile> bench_profiles();
// Looks a profile up by name among fuzz and benchmark profiles (nullptr if unknown).
const GeneratorProfile* find_profile(const char* name);

// Book configuration used with the profiles: the three-band test tick table over [1.00, 100.00].
// Test-only values, not BIST tick sizes.
matching::BookConfig fuzz_config(const GeneratorProfile& profile);

class CommandGenerator {
public:
    CommandGenerator(const GeneratorProfile& profile, const matching::BookConfig& config,
                     std::uint64_t seed);

    // Next command, chosen by looking at `view` (which must have processed all earlier commands).
    matching::Command next(const matching::ReferenceEngine& view);

private:
    Price price_at(std::int64_t idx) const;
    std::int64_t clamp_idx(std::int64_t idx) const;
    std::int64_t index_of_touch_or_anchor(const matching::ReferenceEngine& view,
                                          matching::Side side) const;
    Price pick_limit_price(const matching::ReferenceEngine& view, matching::Side side,
                           bool aggressive);
    Price pick_invalid_price(Price valid);
    Quantity pick_qty();
    unsigned stale_pct(unsigned floor) const;
    matching::OrderId pick_new_id();
    matching::OrderId pick_stale_id();

    matching::Command make_new(const matching::ReferenceEngine& view, matching::OrderType type);
    matching::Command make_cancel(const matching::ReferenceEngine& view);
    matching::Command make_replace(const matching::ReferenceEngine& view);

    GeneratorProfile profile_;
    matching::BookConfig config_;
    Rng rng_;
    std::int64_t min_idx_;
    std::int64_t max_idx_;
    std::int64_t anchor_idx_;
    std::int64_t clock_ns_;
    matching::OrderId next_id_ = 1;
};

// The full command stream of `count` commands for (profile, seed), generated against the
// reference engine's evolving book.
std::vector<matching::Command> generate_stream(const GeneratorProfile& profile, std::uint64_t seed,
                                               std::uint64_t count);

}  // namespace bistlab::testing
