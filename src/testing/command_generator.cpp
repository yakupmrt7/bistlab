#include "bistlab/testing/command_generator.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace bistlab::testing {

using matching::Command;
using matching::OrderId;
using matching::OrderType;
using matching::ReferenceEngine;
using matching::Side;

namespace {

// clang-format off
constexpr std::array<GeneratorProfile, 7> kProfiles{{
    //  name                limit mkt ioc fok cxl rep  aggr inval maxq big  part spread cap  depth
    {"balanced",             40,   4,  8,  5, 22, 21,   25,   3,   20,  3,   4,   8,   1024,  0},
    {"crossing-heavy",       45,   8, 12,  8, 12, 15,   60,   2,   10,  2,   6,   3,    512,  0},
    {"cancel-heavy",         30,   2,  3,  2, 45, 18,   15,   3,   30,  1,   4,  12,   2048,  0},
    {"sweep-heavy",          55,  12, 12, 10,  5,  6,   35,   2,   15, 30,   5,  40,   4096,  0},
    {"self-trade-heavy",     45,   6, 10,  8, 12, 19,   45,   2,    8,  2,   2,   4,    512,  0},
    {"capacity-pressure",    60,   3,  4,  3, 10, 20,   10,   3,    5,  1,   3,  30,     24,  0},
    {"invalid-heavy",        40,   5,  8,  5, 20, 22,   30,  30,   12,  3,   3,   6,    256,  0},
}};
// clang-format on

// clang-format off
constexpr std::array<GeneratorProfile, 4> kBenchProfiles{{
    //  name                   limit mkt ioc fok cxl rep  aggr inval maxq big  part spread  cap  depth
    {"bench-add-heavy",         64,   2,  4,  0, 12, 18,    6,   0,   20,  0,  16,   30,  4096, 3000},
    {"bench-cancel-heavy",      30,   1,  2,  0, 55, 12,    8,   0,   20,  0,  16,   20,  2048, 1000},
    {"bench-sweep-heavy",       50,  10, 14,  6,  8, 12,   35,   0,   20, 25,  16,   25,  4096, 2000},
    {"bench-wide-book",         60,   3,  5,  0, 14, 18,    6,   0,   20,  0,  16,  250,  4096, 3500},
}};
// clang-format on

// The three-band table used across the tests; band boundaries at 10.00 and 50.00 are crossed by
// the anchor price, so the fuzzer exercises the piecewise tick lattice constantly.
matching::BookConfig make_config(std::uint32_t cap) {
    const auto p = [](const char* s) { return *Price::parse(s); };
    auto ticks =
        *TickTable::create({{p("1"), p("0.01")}, {p("10"), p("0.05")}, {p("50"), p("0.25")}});
    return *matching::BookConfig::create(std::move(ticks), p("1.00"), p("100.00"), cap);
}

}  // namespace

std::span<const GeneratorProfile> fuzz_profiles() {
    return kProfiles;
}

std::span<const GeneratorProfile> bench_profiles() {
    return kBenchProfiles;
}

const GeneratorProfile* find_profile(const char* name) {
    for (const GeneratorProfile& p : kProfiles) {
        if (std::strcmp(p.name, name) == 0)
            return &p;
    }
    for (const GeneratorProfile& p : kBenchProfiles) {
        if (std::strcmp(p.name, name) == 0)
            return &p;
    }
    return nullptr;
}

matching::BookConfig fuzz_config(const GeneratorProfile& profile) {
    return make_config(profile.max_open_orders);
}

CommandGenerator::CommandGenerator(const GeneratorProfile& profile,
                                   const matching::BookConfig& config, std::uint64_t seed)
    : profile_(profile),
      config_(config),
      rng_(seed),
      min_idx_(config.ticks.index_of(config.min_price)),
      max_idx_(config.ticks.index_of(config.max_price)),
      anchor_idx_(config.ticks.index_of(*Price::parse("10.00"))),
      clock_ns_(1'704'178'800LL * 1'000'000'000LL) {
}  // 2024-01-02T07:00:00Z, arbitrary fixed start

Price CommandGenerator::price_at(std::int64_t idx) const {
    return config_.ticks.price_at(clamp_idx(idx));
}

std::int64_t CommandGenerator::clamp_idx(std::int64_t idx) const {
    return std::clamp(idx, min_idx_, max_idx_);
}

std::int64_t CommandGenerator::index_of_touch_or_anchor(const ReferenceEngine& view,
                                                        Side side) const {
    const auto touch = side == Side::Buy ? view.best_bid() : view.best_ask();
    return touch ? config_.ticks.index_of(*touch) : anchor_idx_;
}

Price CommandGenerator::pick_limit_price(const ReferenceEngine& view, Side side, bool aggressive) {
    const auto spread = static_cast<std::uint64_t>(profile_.spread_ticks);
    const auto jitter = static_cast<std::int64_t>(rng_.below(3));
    std::int64_t idx = 0;
    if (side == Side::Buy) {
        if (aggressive) {  // at or through the best ask
            idx = index_of_touch_or_anchor(view, Side::Sell) + jitter;
        } else {  // near/behind the best bid, sometimes improving it by one tick
            idx = index_of_touch_or_anchor(view, Side::Buy) + 1 -
                  static_cast<std::int64_t>(rng_.below(spread + 2));
        }
    } else {
        if (aggressive) {
            idx = index_of_touch_or_anchor(view, Side::Buy) - jitter;
        } else {
            idx = index_of_touch_or_anchor(view, Side::Sell) - 1 +
                  static_cast<std::int64_t>(rng_.below(spread + 2));
        }
    }
    return price_at(idx);
}

Price CommandGenerator::pick_invalid_price(Price valid) {
    switch (rng_.below(5)) {
        case 0:
            return Price::from_raw(valid.raw() + 1);  // off the tick lattice
        case 1:
            return config_.max_price + config_.ticks.tick_at(config_.max_price);  // above range
        case 2:
            return config_.min_price - config_.ticks.tick_at(config_.min_price);  // below range
        case 3:
            return Price{};  // zero
        default:
            return Price::from_raw(-valid.raw());  // negative
    }
}

Quantity CommandGenerator::pick_qty() {
    std::uint64_t q = 1 + rng_.below(profile_.max_qty);
    if (rng_.chance_pct(profile_.pct_big_qty))
        q = profile_.max_qty * (2 + rng_.below(9)) + rng_.below(profile_.max_qty);
    return Quantity::from_raw(q);
}

OrderId CommandGenerator::pick_new_id() {
    return next_id_++;
}

// An id that was issued at some point: it may be resting, filled, or canceled.
OrderId CommandGenerator::pick_stale_id() {
    if (next_id_ == 1)
        return 1;
    return 1 + rng_.below(next_id_ - 1);
}

Command CommandGenerator::make_new(const ReferenceEngine& view, OrderType type) {
    // Benchmark profiles keep the book near a target depth: once it is reached, new passive
    // orders are replaced by cancels of live orders, so depth (and level count) stay steady.
    if (type == OrderType::Limit && profile_.target_depth != 0 &&
        view.resting_count() >= profile_.target_depth) {
        return make_cancel(view);
    }
    const auto side = rng_.below(2) == 0 ? Side::Buy : Side::Sell;
    const auto participant =
        static_cast<matching::ParticipantId>(1 + rng_.below(profile_.participants));
    OrderId id = pick_new_id();
    Quantity qty = pick_qty();

    Price price;
    if (type == OrderType::Market) {
        // The price field of a Market order must be ignored; sometimes fill it with garbage.
        if (rng_.chance_pct(50))
            price = Price::from_raw(static_cast<std::int64_t>(rng_.below(1'000'000)));
    } else {
        price = pick_limit_price(view, side, rng_.chance_pct(profile_.pct_aggressive));
    }

    if (rng_.chance_pct(profile_.pct_invalid)) {
        switch (rng_.below(5)) {
            case 0:
                qty = Quantity{};
                break;
            case 1:
                id = 0;
                break;
            case 2:  // duplicate of a live order (or a stale id, which may still be live)
                id = view.resting_count() > 0 ? view.resting_at(rng_.below(view.resting_count())).id
                                              : pick_stale_id();
                break;
            case 3:
                if (type != OrderType::Market)
                    price = pick_invalid_price(price);
                break;
            default:
                id = pick_stale_id();
                break;
        }
    }
    return Command::new_order(Timestamp::from_unix_ns(clock_ns_), id, participant, side, type,
                              price, qty);
}

// Percentage of cancels/replaces aimed at stale ids. Fuzz profiles always include a floor of
// stale targets (cancel-after-fill coverage); benchmark profiles (target_depth != 0) use exactly
// pct_invalid so their streams contain no rejected commands when it is 0.
unsigned CommandGenerator::stale_pct(unsigned floor) const {
    return profile_.target_depth != 0 ? profile_.pct_invalid
                                      : std::max(profile_.pct_invalid, floor);
}

Command CommandGenerator::make_cancel(const ReferenceEngine& view) {
    OrderId id = 0;
    if (view.resting_count() > 0 && !rng_.chance_pct(stale_pct(10))) {
        id = view.resting_at(rng_.below(view.resting_count())).id;
    } else {
        id = rng_.chance_pct(10) ? 0 : pick_stale_id();  // unknown / already filled / id 0
    }
    return Command::cancel(Timestamp::from_unix_ns(clock_ns_), id);
}

Command CommandGenerator::make_replace(const ReferenceEngine& view) {
    OrderId id = 0;
    Price price;
    Quantity qty;
    if (view.resting_count() > 0 && !rng_.chance_pct(stale_pct(5))) {
        const auto& target = view.resting_at(rng_.below(view.resting_count()));
        id = target.id;
        // Price: same, nudged by a few ticks, or aimed across the book.
        switch (rng_.below(4)) {
            case 0:
            case 1:
                price = target.price;
                break;
            case 2: {
                const auto delta = static_cast<std::int64_t>(rng_.below(7)) - 3;
                price = price_at(config_.ticks.index_of(target.price) + delta);
                break;
            }
            default:
                price = pick_limit_price(view, target.side, rng_.chance_pct(50));
                break;
        }
        // Quantity: shrink (keeps priority if price unchanged), same, or grow.
        const std::uint64_t old_q = target.qty.raw();
        switch (rng_.below(5)) {
            case 0:
            case 1:
                qty = Quantity::from_raw(1 + rng_.below(old_q));
                break;
            case 2:
                qty = target.qty;
                break;
            default:
                qty = Quantity::from_raw(old_q + 1 + rng_.below(profile_.max_qty));
                break;
        }
        if (rng_.chance_pct(profile_.pct_invalid)) {
            if (rng_.below(2) == 0)
                qty = Quantity{};
            else
                price = pick_invalid_price(price);
        }
    } else {
        id = pick_stale_id();
        price = price_at(anchor_idx_);
        qty = pick_qty();
    }
    return Command::replace(Timestamp::from_unix_ns(clock_ns_), id, price, qty);
}

Command CommandGenerator::next(const ReferenceEngine& view) {
    clock_ns_ += 1 + static_cast<std::int64_t>(rng_.below(1000));

    // The anchor only matters while a side of the book is empty; let it drift occasionally.
    if (rng_.below(8) == 0)
        anchor_idx_ = clamp_idx(anchor_idx_ + static_cast<std::int64_t>(rng_.below(3)) - 1);

    const unsigned total = profile_.w_limit + profile_.w_market + profile_.w_ioc + profile_.w_fok +
                           profile_.w_cancel + profile_.w_replace;
    auto r = static_cast<unsigned>(rng_.below(total));
    if (r < profile_.w_limit)
        return make_new(view, OrderType::Limit);
    r -= profile_.w_limit;
    if (r < profile_.w_market)
        return make_new(view, OrderType::Market);
    r -= profile_.w_market;
    if (r < profile_.w_ioc)
        return make_new(view, OrderType::Ioc);
    r -= profile_.w_ioc;
    if (r < profile_.w_fok)
        return make_new(view, OrderType::Fok);
    r -= profile_.w_fok;
    if (r < profile_.w_cancel)
        return make_cancel(view);
    return make_replace(view);
}

std::vector<Command> generate_stream(const GeneratorProfile& profile, std::uint64_t seed,
                                     std::uint64_t count) {
    const matching::BookConfig config = fuzz_config(profile);
    ReferenceEngine ref(config);
    CommandGenerator gen(profile, config, seed);
    std::vector<Command> out;
    out.reserve(count);
    for (std::uint64_t i = 0; i < count; ++i) {
        out.push_back(gen.next(ref));
        ref.process(out.back(), [](const matching::Event&) {});
    }
    return out;
}

}  // namespace bistlab::testing
