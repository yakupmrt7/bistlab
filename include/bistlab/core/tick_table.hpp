#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "bistlab/core/price.hpp"

namespace bistlab {

// Piecewise-constant tick size: the tick depends on the price band. Valid prices are the
// lattice points of the bands, and every valid price has a dense integer index (0 = lowest valid
// price), which is what array-indexed price ladders use.
//
// The band table is configuration. TODO(verify): BIST tick-size tables must come from exchange
// sources at implementation time, never hardcoded from old articles (PLAN.md section 6).
//
// Band rules (checked by create()):
//  - non-empty, ticks > 0, band starts strictly ascending, first start > 0;
//  - every start is a multiple of its own tick and of the previous band's tick, so a band ends
//    exactly on a lattice point of the band below it.
class TickTable {
public:
    struct Band {
        Price from;  // inclusive lower bound of the band; the band extends to the next `from`
        Price tick;  // tick size inside the band
    };

    static std::optional<TickTable> create(std::vector<Band> bands);
    // One band starting at `lowest` (default: `tick` itself). Aborts on invalid input.
    static TickTable uniform(Price tick, Price lowest);
    static TickTable uniform(Price tick) { return uniform(tick, tick); }

    [[nodiscard]] const std::vector<Band>& bands() const { return bands_; }
    [[nodiscard]] Price lowest() const { return bands_.front().from; }

    // True iff `p` >= lowest() and lies on the tick lattice of its band.
    [[nodiscard]] bool is_valid(Price p) const;
    // Tick size of the band containing p. Precondition: p >= lowest().
    [[nodiscard]] Price tick_at(Price p) const;
    // Dense index of a valid price. Precondition: is_valid(p).
    [[nodiscard]] std::int64_t index_of(Price p) const;
    // Inverse of index_of. Precondition: idx >= 0.
    [[nodiscard]] Price price_at(std::int64_t idx) const;

private:
    TickTable(std::vector<Band> bands, std::vector<std::int64_t> base_index)
        : bands_(std::move(bands)), base_index_(std::move(base_index)) {}

    [[nodiscard]] std::size_t band_of_price(Price p) const;

    std::vector<Band> bands_;
    std::vector<std::int64_t> base_index_;  // index of each band's first price
};

}  // namespace bistlab
