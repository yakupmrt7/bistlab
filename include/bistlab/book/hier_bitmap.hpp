#pragma once

// Hierarchical occupancy bitmap over [0, n): level 0 has one bit per index, level k+1 has one bit
// per 64-bit word of level k (set iff that word is non-zero). find_next/find_prev/find_first/
// find_last are O(number of levels) word operations (3 levels cover 262 144 indices), which is
// what lets an array-indexed price ladder find the best/next non-empty level without scanning.

#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace bistlab::book {

class HierBitmap {
public:
    static constexpr std::size_t npos = static_cast<std::size_t>(-1);

    explicit HierBitmap(std::size_t n) : size_(n) {
        std::size_t bits = n == 0 ? 1 : n;
        for (;;) {
            const std::size_t words = (bits + 63) / 64;
            levels_.emplace_back(words, 0);
            if (words == 1)
                break;
            bits = words;
        }
    }

    void set(std::size_t i) {
        for (auto& level : levels_) {
            level[i >> 6] |= 1ULL << (i & 63);
            i >>= 6;
        }
    }

    void clear(std::size_t i) {
        for (auto& level : levels_) {
            level[i >> 6] &= ~(1ULL << (i & 63));
            if (level[i >> 6] != 0)
                return;  // word still non-empty: summary stays set
            i >>= 6;
        }
    }

    void reset() {
        for (auto& level : levels_) {
            for (std::uint64_t& w : level)
                w = 0;
        }
    }

    [[nodiscard]] bool test(std::size_t i) const { return (levels_[0][i >> 6] >> (i & 63)) & 1ULL; }
    [[nodiscard]] bool any() const { return levels_.back()[0] != 0; }

    // First set index >= i, or npos.
    [[nodiscard]] std::size_t find_next(std::size_t i) const {
        std::size_t pos = i;
        for (std::size_t lv = 0; lv < levels_.size(); ++lv) {
            const std::size_t word = pos >> 6;
            if (word >= levels_[lv].size())
                return npos;
            const std::uint64_t w = levels_[lv][word] & (~0ULL << (pos & 63));
            if (w != 0) {
                pos = (word << 6) + static_cast<std::size_t>(std::countr_zero(w));
                for (std::size_t d = lv; d > 0; --d) {
                    pos = (pos << 6) +
                          static_cast<std::size_t>(std::countr_zero(levels_[d - 1][pos]));
                }
                return pos;
            }
            pos = word + 1;
        }
        return npos;
    }

    // Last set index <= i, or npos.
    [[nodiscard]] std::size_t find_prev(std::size_t i) const {
        std::size_t pos = i;
        for (std::size_t lv = 0; lv < levels_.size(); ++lv) {
            const std::size_t word = pos >> 6;
            const std::size_t shift = pos & 63;
            const std::uint64_t mask = shift == 63 ? ~0ULL : ((1ULL << (shift + 1)) - 1);
            const std::uint64_t w = levels_[lv][word] & mask;
            if (w != 0) {
                pos = (word << 6) + 63 - static_cast<std::size_t>(std::countl_zero(w));
                for (std::size_t d = lv; d > 0; --d) {
                    pos = (pos << 6) + 63 -
                          static_cast<std::size_t>(std::countl_zero(levels_[d - 1][pos]));
                }
                return pos;
            }
            if (word == 0)
                return npos;
            pos = word - 1;
        }
        return npos;
    }

    [[nodiscard]] std::size_t find_first() const { return size_ == 0 ? npos : find_next(0); }
    [[nodiscard]] std::size_t find_last() const { return size_ == 0 ? npos : find_prev(size_ - 1); }

private:
    std::size_t size_;
    std::vector<std::vector<std::uint64_t>> levels_;
};

}  // namespace bistlab::book
