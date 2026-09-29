#pragma once

// Fixed-capacity order pool: every resting order lives in one preallocated array and is
// addressed by a 32-bit index. Allocation and release are O(1) free-list operations and never
// touch the heap after construction.

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "bistlab/book/level.hpp"
#include "bistlab/core/price.hpp"
#include "bistlab/core/quantity.hpp"
#include "bistlab/matching/types.hpp"

namespace bistlab::book {

struct OrderNode {
    matching::OrderId id = 0;
    Quantity qty;  // open quantity
    Price price;
    matching::ParticipantId participant = 0;
    matching::Side side = matching::Side::Buy;
    std::uint32_t prev = kNil;  // neighbours in the level FIFO; `next` doubles as free-list link
    std::uint32_t next = kNil;
};

class OrderPool {
public:
    explicit OrderPool(std::uint32_t capacity) : nodes_(capacity) { clear(); }

    // Precondition: size() < capacity(). The engines check capacity before allocating.
    std::uint32_t allocate() {
        assert(free_head_ != kNil && "order pool exhausted");
        const std::uint32_t idx = free_head_;
        free_head_ = nodes_[idx].next;
        ++size_;
        return idx;
    }

    void release(std::uint32_t idx) {
        nodes_[idx].next = free_head_;
        free_head_ = idx;
        --size_;
    }

    void clear() {
        const auto cap = static_cast<std::uint32_t>(nodes_.size());
        for (std::uint32_t i = 0; i < cap; ++i)
            nodes_[i].next = i + 1 < cap ? i + 1 : kNil;
        free_head_ = cap > 0 ? 0 : kNil;
        size_ = 0;
    }

    OrderNode& operator[](std::uint32_t idx) { return nodes_[idx]; }
    const OrderNode& operator[](std::uint32_t idx) const { return nodes_[idx]; }

    [[nodiscard]] std::uint32_t size() const { return size_; }
    [[nodiscard]] std::uint32_t capacity() const {
        return static_cast<std::uint32_t>(nodes_.size());
    }

private:
    std::vector<OrderNode> nodes_;
    std::uint32_t free_head_ = kNil;
    std::uint32_t size_ = 0;
};

}  // namespace bistlab::book
