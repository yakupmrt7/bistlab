#include "bistlab/core/latency_histogram.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "bistlab/testing/rng.hpp"

namespace bistlab {
namespace {

TEST(LatencyHistogram, EmptyIsZero) {
    const LatencyHistogram h;
    EXPECT_EQ(h.count(), 0U);
    EXPECT_EQ(h.max(), 0U);
    EXPECT_EQ(h.min(), 0U);
    EXPECT_EQ(h.percentile(50), 0U);
    EXPECT_EQ(h.mean(), 0.0);
}

TEST(LatencyHistogram, SmallValuesAreExact) {
    LatencyHistogram h;
    for (std::uint64_t v = 0; v < 128; ++v)
        h.record(v);
    EXPECT_EQ(h.count(), 128U);
    EXPECT_EQ(h.min(), 0U);
    EXPECT_EQ(h.max(), 127U);
    EXPECT_EQ(h.percentile(100), 127U);
    EXPECT_EQ(h.percentile(50), 63U);  // 64th of 128 samples: value 63
    EXPECT_DOUBLE_EQ(h.mean(), 63.5);
}

TEST(LatencyHistogram, IndexAndBoundsAreConsistent) {
    // Every index's bounds map back to that index, adjacent buckets tile the number line, and
    // the relative width stays below 1/64.
    std::uint64_t expected_lower = 0;
    for (std::size_t i = 0; i < LatencyHistogram::kBuckets; ++i) {
        const std::uint64_t lo = LatencyHistogram::lower_bound_of(i);
        const std::uint64_t hi = LatencyHistogram::upper_bound_of(i);
        ASSERT_EQ(lo, expected_lower) << i;
        ASSERT_EQ(LatencyHistogram::index_of(lo), i);
        ASSERT_EQ(LatencyHistogram::index_of(hi), i);
        if (lo >= 128) {
            ASSERT_LE(static_cast<double>(hi - lo) / static_cast<double>(lo), 1.0 / 64.0);
        }
        expected_lower = hi + 1;
    }
    EXPECT_EQ(LatencyHistogram::index_of(~0ULL) < LatencyHistogram::kBuckets, true);
}

TEST(LatencyHistogram, PercentilesNeverUnderstateAndStayWithinError) {
    bistlab::testing::Rng rng(3);
    LatencyHistogram h;
    std::vector<std::uint64_t> values;
    for (int i = 0; i < 100'000; ++i) {
        // Mix of scales: tens of ns up to tens of ms.
        const std::uint64_t v = 20 + rng.below(1ULL << (4 + rng.below(22)));
        values.push_back(v);
        h.record(v);
    }
    std::sort(values.begin(), values.end());
    for (const double p : {1.0, 50.0, 90.0, 99.0, 99.9, 99.99}) {
        const auto rank = static_cast<std::size_t>(
            std::max(1.0, std::ceil(p / 100.0 * static_cast<double>(values.size()))));
        const std::uint64_t exact = values[rank - 1];
        const std::uint64_t got = h.percentile(p);
        EXPECT_GE(got, exact) << "p" << p;  // upper-bound convention: never understates
        EXPECT_LE(static_cast<double>(got), static_cast<double>(exact) * (1.0 + 1.0 / 64.0) + 1.0)
            << "p" << p;
    }
    EXPECT_EQ(h.percentile(100), values.back());
    EXPECT_EQ(h.max(), values.back());
    EXPECT_EQ(h.min(), values.front());
}

TEST(LatencyHistogram, MergeEqualsRecordingEverythingInOne) {
    bistlab::testing::Rng rng(4);
    LatencyHistogram a;
    LatencyHistogram b;
    LatencyHistogram both;
    for (int i = 0; i < 5000; ++i) {
        const std::uint64_t v = rng.below(1'000'000);
        (i % 2 == 0 ? a : b).record(v);
        both.record(v);
    }
    a.merge(b);
    EXPECT_EQ(a.count(), both.count());
    EXPECT_EQ(a.max(), both.max());
    EXPECT_EQ(a.min(), both.min());
    for (const double p : {50.0, 99.0, 99.9}) {
        EXPECT_EQ(a.percentile(p), both.percentile(p));
    }
}

TEST(LatencyHistogram, HandlesVeryLargeValues) {
    LatencyHistogram h;
    h.record(1ULL << 40);
    h.record((1ULL << 62) + 12345);
    EXPECT_EQ(h.max(), (1ULL << 62) + 12345);
    EXPECT_EQ(h.percentile(100), (1ULL << 62) + 12345);
    EXPECT_GE(h.percentile(50), 1ULL << 40);
}

}  // namespace
}  // namespace bistlab
