#pragma once

// Level store design B: an array-indexed price ladder. Every lattice price in
// [min_price, max_price] owns a slot (index = tick index), so finding a level is one index
// computation, and a hierarchical bitmap of non-empty slots finds the best/next level in a few
// word operations. Memory is proportional to the price range, not to the number of orders.

#include <cassert>
#include <cstddef>
#include <vector>

#include "bistlab/book/hier_bitmap.hpp"
#include "bistlab/book/level.hpp"
#include "bistlab/core/tick_table.hpp"
#include "bistlab/matching/types.hpp"

namespace bistlab::book {

class LadderLevels {
public:
    static constexpr const char* kName = "ladder";

    LadderLevels(const matching::BookConfig& config, bool is_bid)
        : ticks_(config.ticks),
          base_(config.ticks.index_of(config.min_price)),
          levels_(static_cast<std::size_t>(config.tick_count())),
          occupied_(levels_.size()),
          is_bid_(is_bid) {}

    // Precondition for all price arguments: on the lattice and inside [min_price, max_price].
    Level* find(Price p) {
        Level& l = levels_[slot(p)];
        return l.count > 0 ? &l : nullptr;
    }

    // Precondition: a level exists at `p` (the engine only asks for levels that hold an order).
    Level& at(Price p) {
        Level& l = levels_[slot(p)];
        assert(l.count > 0 && "no level at this price");
        return l;
    }

    Level* find_or_create(Price p) {
        const std::size_t i = slot(p);
        Level& l = levels_[i];
        if (l.count == 0) {
            l = Level{};
            l.price = p;
            occupied_.set(i);
        }
        return &l;
    }

    Level* best() {
        const std::size_t i = is_bid_ ? occupied_.find_last() : occupied_.find_first();
        return i == HierBitmap::npos ? nullptr : &levels_[i];
    }

    void erase(Price p) {
        const std::size_t i = slot(p);
        levels_[i] = Level{};
        occupied_.clear(i);
    }
    // Precondition: the store is non-empty. Works on the slot index directly (no null pointer).
    void erase_best() {
        const std::size_t i = is_bid_ ? occupied_.find_last() : occupied_.find_first();
        assert(i != HierBitmap::npos && "erase_best on an empty store");
        levels_[i] = Level{};
        occupied_.clear(i);
    }

    void clear() {
        for (std::size_t i = occupied_.find_first(); i != HierBitmap::npos;
             i = occupied_.find_next(i + 1)) {
            levels_[i] = Level{};
        }
        occupied_.reset();
    }

    // Visits levels best -> worst until `f(const Level&)` returns false.
    template <class F>
    void for_each_level(F&& f) const {
        if (is_bid_) {
            for (std::size_t i = occupied_.find_last(); i != HierBitmap::npos;
                 i = i == 0 ? HierBitmap::npos : occupied_.find_prev(i - 1)) {
                if (!f(levels_[i]))
                    return;
            }
        } else {
            for (std::size_t i = occupied_.find_first(); i != HierBitmap::npos;
                 i = occupied_.find_next(i + 1)) {
                if (!f(levels_[i]))
                    return;
            }
        }
    }

private:
    [[nodiscard]] std::size_t slot(Price p) const {
        return static_cast<std::size_t>(ticks_.index_of(p) - base_);
    }

    TickTable ticks_;
    std::int64_t base_;
    std::vector<Level> levels_;
    HierBitmap occupied_;
    bool is_bid_;
};

}  // namespace bistlab::book
