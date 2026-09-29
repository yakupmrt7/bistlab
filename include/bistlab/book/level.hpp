#pragma once

#include <cstdint>

#include "bistlab/core/price.hpp"
#include "bistlab/core/quantity.hpp"

namespace bistlab::book {

inline constexpr std::uint32_t kNil = 0xFFFFFFFFU;

// One price level: aggregate quantity and the head/tail of an intrusive FIFO of pool indices.
// A level exists in a store iff it has at least one order (count > 0).
struct Level {
    Price price;
    Quantity total;             // sum of open quantities of the queued orders
    std::uint32_t head = kNil;  // first in time priority
    std::uint32_t tail = kNil;
    std::uint32_t count = 0;
};

}  // namespace bistlab::book
