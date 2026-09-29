#pragma once

// Helpers shared by the matching tests: price/qty literals, a common test BookConfig, command
// builders, and event-log normalisation.

#include <cstdint>
#include <vector>

#include "bistlab/matching/types.hpp"

namespace bistlab::matching::testing {

inline Price P(const char* s) {
    return *Price::parse(s);
}
inline Quantity Q(std::uint64_t n) {
    return Quantity::from_raw(n);
}

// Test-only tick table (not a BIST table): 0.01 in [1, 10), 0.05 in [10, 50), 0.25 from 50.
inline TickTable three_band_ticks() {
    return *TickTable::create({{P("1"), P("0.01")}, {P("10"), P("0.05")}, {P("50"), P("0.25")}});
}

inline BookConfig test_config(std::uint32_t max_open_orders = 16) {
    return *BookConfig::create(three_band_ticks(), P("1.00"), P("100.00"), max_open_orders);
}

// Events with seq and ts zeroed, for comparing against hand-written expectations.
inline std::vector<Event> stripped(std::vector<Event> events) {
    for (Event& e : events) {
        e.seq = 0;
        e.ts = Timestamp{};
    }
    return events;
}

// Collects events from an engine into a vector; usable as a `sink`.
struct VectorSink {
    std::vector<Event>* out;
    void operator()(const Event& e) const { out->push_back(e); }
};

}  // namespace bistlab::matching::testing
