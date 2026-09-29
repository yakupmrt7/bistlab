#pragma once

// Log-linear latency histogram in the spirit of HdrHistogram (full distribution, not averages):
// 128 linear sub-buckets per power of two, i.e. a relative error below 1/64 (~1.6%) for any value,
// and exact counts for values < 128. Fixed size (no allocation after construction), values in
// nanoseconds as uint64. Percentiles report the *upper* bound of the bucket holding the sample,
// so they never understate a latency. This is a small in-repo implementation, not the
// HdrHistogram library.

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace bistlab {

class LatencyHistogram {
public:
    static constexpr std::size_t kBuckets = 58 * 64 + 64;  // shifts 0..57

    void record(std::uint64_t v) {
        ++counts_[index_of(v)];
        ++total_;
        sum_ += static_cast<long double>(v);
        if (v > max_)
            max_ = v;
        if (v < min_)
            min_ = v;
    }

    void merge(const LatencyHistogram& o) {
        for (std::size_t i = 0; i < kBuckets; ++i)
            counts_[i] += o.counts_[i];
        total_ += o.total_;
        sum_ += o.sum_;
        if (o.max_ > max_)
            max_ = o.max_;
        if (o.min_ < min_)
            min_ = o.min_;
    }

    [[nodiscard]] std::uint64_t count() const { return total_; }
    [[nodiscard]] std::uint64_t max() const { return total_ == 0 ? 0 : max_; }
    [[nodiscard]] std::uint64_t min() const { return total_ == 0 ? 0 : min_; }
    [[nodiscard]] double mean() const {
        return total_ == 0 ? 0.0 : static_cast<double>(sum_ / static_cast<long double>(total_));
    }

    // Smallest bucket upper bound such that at least `p` percent of samples are <= it
    // (p in (0, 100]); clamped to max() so p=100 is exact.
    [[nodiscard]] std::uint64_t percentile(double p) const {
        if (total_ == 0)
            return 0;
        const auto target =
            static_cast<std::uint64_t>(static_cast<double>(total_) * p / 100.0 + 0.999999999);
        const std::uint64_t need = target == 0 ? 1 : (target > total_ ? total_ : target);
        std::uint64_t seen = 0;
        for (std::size_t i = 0; i < kBuckets; ++i) {
            seen += counts_[i];
            if (seen >= need) {
                const std::uint64_t upper = upper_bound_of(i);
                return upper > max_ ? max_ : upper;
            }
        }
        return max_;
    }

    static std::size_t index_of(std::uint64_t v) {
        const auto width = static_cast<std::size_t>(std::bit_width(v | 127ULL));  // >= 7
        const std::size_t shift = width - 7;
        return shift * 64 + static_cast<std::size_t>(v >> shift);
    }
    static std::uint64_t lower_bound_of(std::size_t idx) {
        if (idx < 128)
            return idx;
        const std::size_t shift = idx / 64 - 1;
        return static_cast<std::uint64_t>(idx - shift * 64) << shift;
    }
    static std::uint64_t upper_bound_of(std::size_t idx) {
        if (idx < 128)
            return idx;
        const std::size_t shift = idx / 64 - 1;
        return lower_bound_of(idx) + ((1ULL << shift) - 1);
    }

private:
    std::array<std::uint64_t, kBuckets> counts_{};
    std::uint64_t total_ = 0;
    std::uint64_t max_ = 0;
    std::uint64_t min_ = ~0ULL;
    long double sum_ = 0;
};

}  // namespace bistlab
