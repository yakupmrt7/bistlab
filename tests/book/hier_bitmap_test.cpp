#include "bistlab/book/hier_bitmap.hpp"

#include <gtest/gtest.h>

#include <set>

#include "bistlab/testing/rng.hpp"

namespace bistlab::book {
namespace {

constexpr std::size_t kNpos = HierBitmap::npos;

TEST(HierBitmap, EmptyFindsNothing) {
    for (const std::size_t n :
         {std::size_t{1}, std::size_t{64}, std::size_t{65}, std::size_t{5000}}) {
        const HierBitmap b(n);
        EXPECT_FALSE(b.any());
        EXPECT_EQ(b.find_first(), kNpos);
        EXPECT_EQ(b.find_last(), kNpos);
        EXPECT_EQ(b.find_next(0), kNpos);
        EXPECT_EQ(b.find_prev(n - 1), kNpos);
    }
}

TEST(HierBitmap, SingleBitsAtWordAndLevelBoundaries) {
    HierBitmap b(70'000);  // three levels
    for (const std::size_t i :
         {std::size_t{0}, std::size_t{1}, std::size_t{62}, std::size_t{63}, std::size_t{64},
          std::size_t{4095}, std::size_t{4096}, std::size_t{4097}, std::size_t{69'999}}) {
        b.set(i);
        EXPECT_TRUE(b.test(i));
        EXPECT_EQ(b.find_first(), i);
        EXPECT_EQ(b.find_last(), i);
        EXPECT_EQ(b.find_next(0), i);
        EXPECT_EQ(b.find_next(i), i);
        EXPECT_EQ(b.find_next(i + 1), kNpos);
        EXPECT_EQ(b.find_prev(69'999), i);
        EXPECT_EQ(b.find_prev(i), i);
        EXPECT_EQ(i == 0 ? kNpos : b.find_prev(i - 1), kNpos);
        b.clear(i);
        EXPECT_FALSE(b.any());
    }
}

TEST(HierBitmap, ClearKeepsSummaryWhileWordNonEmpty) {
    HierBitmap b(1000);
    b.set(10);
    b.set(11);
    b.clear(10);
    EXPECT_TRUE(b.any());
    EXPECT_EQ(b.find_first(), 11U);
    b.clear(11);
    EXPECT_FALSE(b.any());
}

TEST(HierBitmap, RandomOperationsMatchStdSet) {
    for (const std::size_t n : {std::size_t{1}, std::size_t{63}, std::size_t{64}, std::size_t{65},
                                std::size_t{4096}, std::size_t{4097}, std::size_t{20'000}}) {
        bistlab::testing::Rng rng(n);
        HierBitmap b(n);
        std::set<std::size_t> model;
        for (int step = 0; step < 20'000; ++step) {
            const std::size_t i = rng.below(n);
            if (rng.below(2) == 0) {
                b.set(i);
                model.insert(i);
            } else {
                if (model.count(i) != 0) {
                    b.clear(i);
                    model.erase(i);
                }
            }
            const std::size_t q = rng.below(n);
            auto next = model.lower_bound(q);
            ASSERT_EQ(b.find_next(q), next == model.end() ? kNpos : *next)
                << "n=" << n << " q=" << q;
            auto after = model.upper_bound(q);
            ASSERT_EQ(b.find_prev(q), after == model.begin() ? kNpos : *std::prev(after))
                << "n=" << n << " q=" << q;
            ASSERT_EQ(b.find_first(), model.empty() ? kNpos : *model.begin());
            ASSERT_EQ(b.find_last(), model.empty() ? kNpos : *model.rbegin());
            ASSERT_EQ(b.any(), !model.empty());
            ASSERT_EQ(b.test(i), model.count(i) != 0);
        }
        b.reset();
        EXPECT_FALSE(b.any());
    }
}

}  // namespace
}  // namespace bistlab::book
