#pragma once

// Fixed-capacity hash map OrderId -> pool index: open addressing, linear probing, multiplicative
// hash, backward-shift deletion (no tombstones). The table is sized once so the load factor never
// exceeds 1/2 and lookups stay short; it never allocates after construction. Key 0 marks an empty
// slot, which is safe because order id 0 is invalid [SEM §2].

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "bistlab/book/level.hpp"
#include "bistlab/matching/types.hpp"

namespace bistlab::book {

class IdMap {
public:
    // Holds up to `max_entries` ids.
    explicit IdMap(std::uint32_t max_entries)
        : slots_(
              std::bit_ceil(std::max<std::size_t>(16, static_cast<std::size_t>(max_entries) * 2))),
          mask_(slots_.size() - 1),
          shift_(64 - static_cast<unsigned>(std::countr_zero(slots_.size()))) {}

    [[nodiscard]] std::uint32_t find(matching::OrderId id) const {
        for (std::size_t i = home(id);; i = (i + 1) & mask_) {
            if (slots_[i].key == 0)
                return kNil;  // empty slot first: this also makes find(0) miss
            if (slots_[i].key == id)
                return slots_[i].value;
        }
    }

    // Precondition: id != 0 and not present.
    void insert(matching::OrderId id, std::uint32_t value) {
        std::size_t i = home(id);
        while (slots_[i].key != 0)
            i = (i + 1) & mask_;
        slots_[i] = Slot{id, value};
    }

    // Precondition: id present.
    void erase(matching::OrderId id) {
        std::size_t i = home(id);
        while (slots_[i].key != id)
            i = (i + 1) & mask_;
        std::size_t j = i;
        for (;;) {
            j = (j + 1) & mask_;
            if (slots_[j].key == 0)
                break;
            const std::size_t k = home(slots_[j].key);
            // Entry j may stay only if its home slot k lies cyclically in (i, j].
            const bool stays = i <= j ? (i < k && k <= j) : (i < k || k <= j);
            if (stays)
                continue;
            slots_[i] = slots_[j];
            i = j;
        }
        slots_[i].key = 0;
    }

    void clear() {
        for (Slot& s : slots_)
            s.key = 0;
    }

private:
    struct Slot {
        matching::OrderId key = 0;
        std::uint32_t value = 0;
    };

    [[nodiscard]] std::size_t home(matching::OrderId id) const {
        return static_cast<std::size_t>((id * 0x9E3779B97F4A7C15ULL) >> shift_);
    }

    std::vector<Slot> slots_;
    std::size_t mask_;
    unsigned shift_;
};

}  // namespace bistlab::book
