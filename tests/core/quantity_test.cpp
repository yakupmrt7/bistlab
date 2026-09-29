#include "bistlab/core/quantity.hpp"

#include <gtest/gtest.h>

namespace bistlab {
namespace {

TEST(Quantity, DefaultIsZero) {
    EXPECT_TRUE(Quantity{}.is_zero());
    EXPECT_EQ(Quantity{}.raw(), 0U);
}

TEST(Quantity, Arithmetic) {
    Quantity a = Quantity::from_raw(10);
    const Quantity b = Quantity::from_raw(4);
    EXPECT_EQ((a + b).raw(), 14U);
    EXPECT_EQ((a - b).raw(), 6U);
    a -= b;
    EXPECT_EQ(a.raw(), 6U);
    a += Quantity::from_raw(1);
    EXPECT_EQ(a.raw(), 7U);
    EXPECT_TRUE((a - a).is_zero());
}

TEST(Quantity, ComparisonAndMin) {
    const Quantity a = Quantity::from_raw(3);
    const Quantity b = Quantity::from_raw(5);
    EXPECT_LT(a, b);
    EXPECT_EQ(Quantity::min(a, b), a);
    EXPECT_EQ(Quantity::min(b, a), a);
    EXPECT_EQ(Quantity::min(a, a), a);
}

#ifndef NDEBUG
TEST(QuantityDeathTest, UnderflowAssertsInDebug) {
    EXPECT_DEATH(
        { [[maybe_unused]] auto q = Quantity::from_raw(1) - Quantity::from_raw(2); }, "underflow");
}
#endif

}  // namespace
}  // namespace bistlab
