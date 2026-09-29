#pragma once

// Level store design A: a contiguous vector of levels kept sorted worst -> best, so the best
// level is the last element. Lookup is a binary search; creating or erasing a level shifts the
// tail (cheap near the touch, where almost all activity is). Capacity is reserved up front:
// there are never more levels than resting orders.

#include <algorithm>
#include <cassert>
#include <ranges>
#include <vector>

#include "bistlab/book/level.hpp"
#include "bistlab/matching/types.hpp"

namespace bistlab::book {

class SortedVectorLevels {
public:
    static constexpr const char* kName = "sorted_vector";

    SortedVectorLevels(const matching::BookConfig& config, bool is_bid) : is_bid_(is_bid) {
        levels_.reserve(config.max_open_orders);
    }

    Level* find(Price p) {
        const auto it = lower(p);
        return it != levels_.end() && it->price == p ? &*it : nullptr;
    }

    // Precondition: a level exists at `p` (the engine only asks for levels that hold an order).
    Level& at(Price p) {
        const auto it = lower(p);
        assert(it != levels_.end() && it->price == p && "no level at this price");
        return *it;
    }

    // Returned pointer is valid until the next find_or_create/erase on this store.
    Level* find_or_create(Price p) {
        auto it = lower(p);
        if (it == levels_.end() || it->price != p) {
            Level fresh;
            fresh.price = p;
            it = levels_.insert(it, fresh);  // within reserved capacity: no allocation
        }
        return &*it;
    }

    Level* best() { return levels_.empty() ? nullptr : &levels_.back(); }
    void erase(Price p) { levels_.erase(lower(p)); }
    void erase_best() { levels_.pop_back(); }
    void clear() { levels_.clear(); }

    // Visits levels best -> worst until `f(const Level&)` returns false.
    template <class F>
    void for_each_level(F&& f) const {
        for (const Level& level : std::views::reverse(levels_)) {
            if (!f(level))
                return;
        }
    }

private:
    std::vector<Level>::iterator lower(Price p) {
        return std::lower_bound(levels_.begin(), levels_.end(), p, [this](const Level& l, Price v) {
            return is_bid_ ? l.price < v : l.price > v;
        });
    }

    std::vector<Level> levels_;
    bool is_bid_;
};

}  // namespace bistlab::book
