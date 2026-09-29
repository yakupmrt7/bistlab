#include "bistlab/book/order_pool.hpp"

#include <gtest/gtest.h>

#include <set>
#include <vector>

namespace bistlab::book {
namespace {

TEST(OrderPool, AllocatesEveryIndexOnceThenReuses) {
    OrderPool pool(5);
    EXPECT_EQ(pool.capacity(), 5U);
    std::set<std::uint32_t> seen;
    for (int i = 0; i < 5; ++i)
        seen.insert(pool.allocate());
    EXPECT_EQ(seen.size(), 5U);
    EXPECT_EQ(pool.size(), 5U);
    for (const auto idx : seen) {
        EXPECT_LT(idx, 5U);
    }

    pool.release(3);
    pool.release(1);
    EXPECT_EQ(pool.size(), 3U);
    EXPECT_EQ(pool.allocate(), 1U);  // LIFO free list
    EXPECT_EQ(pool.allocate(), 3U);
    EXPECT_EQ(pool.size(), 5U);
}

TEST(OrderPool, NodesKeepTheirDataUntilReleased) {
    OrderPool pool(4);
    const auto a = pool.allocate();
    const auto b = pool.allocate();
    pool[a].id = 11;
    pool[b].id = 22;
    EXPECT_EQ(pool[a].id, 11U);
    EXPECT_EQ(pool[b].id, 22U);
}

TEST(OrderPool, ClearRestoresFullCapacity) {
    OrderPool pool(3);
    for (int i = 0; i < 3; ++i)
        pool.allocate();
    pool.clear();
    EXPECT_EQ(pool.size(), 0U);
    std::set<std::uint32_t> seen;
    for (int i = 0; i < 3; ++i)
        seen.insert(pool.allocate());
    EXPECT_EQ(seen, (std::set<std::uint32_t>{0, 1, 2}));
}

}  // namespace
}  // namespace bistlab::book
