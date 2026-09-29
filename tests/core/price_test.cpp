#include "bistlab/core/price.hpp"

#include <gtest/gtest.h>

#include <limits>

namespace bistlab {
namespace {

TEST(Price, RawRoundTripAndScale) {
    EXPECT_EQ(Price::kScale, 10'000);
    EXPECT_EQ(Price::from_raw(123'400).raw(), 123'400);
    EXPECT_EQ(Price{}.raw(), 0);
}

TEST(Price, ComparisonAndArithmetic) {
    const Price a = Price::from_raw(100);
    const Price b = Price::from_raw(250);
    EXPECT_LT(a, b);
    EXPECT_GT(b, a);
    EXPECT_EQ(a, Price::from_raw(100));
    EXPECT_EQ((a + b).raw(), 350);
    EXPECT_EQ((b - a).raw(), 150);
    EXPECT_EQ((a - b).raw(), -150);
}

TEST(Price, ParseValid) {
    EXPECT_EQ(Price::parse("12")->raw(), 120'000);
    EXPECT_EQ(Price::parse("12.3")->raw(), 123'000);
    EXPECT_EQ(Price::parse("12.3400")->raw(), 123'400);
    EXPECT_EQ(Price::parse("0.01")->raw(), 100);
    EXPECT_EQ(Price::parse("0.0001")->raw(), 1);
    EXPECT_EQ(Price::parse("0")->raw(), 0);
    EXPECT_EQ(Price::parse("007.50")->raw(), 75'000);
}

TEST(Price, ParseRejectsMalformed) {
    for (const char* bad :
         {"", ".", "1.", ".5", "-1", "+1", "1.2.3", "1e3", " 1", "1 ", "abc", "1,5"}) {
        EXPECT_FALSE(Price::parse(bad).has_value()) << "input: '" << bad << "'";
    }
}

TEST(Price, ParseRejectsTooManyDecimals) {
    EXPECT_FALSE(Price::parse("1.00001").has_value());
    EXPECT_TRUE(Price::parse("1.00010").has_value() == false);  // 5 digits even if trailing zero
}

TEST(Price, ParseOverflowBoundary) {
    // INT64_MAX raw = 922337203685477.5807
    const auto max = Price::parse("922337203685477.5807");
    ASSERT_TRUE(max.has_value());
    EXPECT_EQ(max->raw(), std::numeric_limits<std::int64_t>::max());
    EXPECT_FALSE(Price::parse("922337203685477.5808").has_value());
    EXPECT_FALSE(Price::parse("922337203685478").has_value());
    EXPECT_FALSE(Price::parse("99999999999999999999999").has_value());
}

TEST(Price, ToString) {
    EXPECT_EQ(Price::from_raw(123'400).to_string(), "12.3400");
    EXPECT_EQ(Price::from_raw(1).to_string(), "0.0001");
    EXPECT_EQ(Price::from_raw(0).to_string(), "0.0000");
    EXPECT_EQ(Price::from_raw(-100).to_string(), "-0.0100");
    EXPECT_EQ(Price::from_raw(std::numeric_limits<std::int64_t>::max()).to_string(),
              "922337203685477.5807");
    EXPECT_EQ(Price::from_raw(std::numeric_limits<std::int64_t>::min()).to_string(),
              "-922337203685477.5808");
}

TEST(Price, ParseToStringRoundTrip) {
    for (const char* s : {"0.0000", "0.0100", "1.0000", "99.9900", "1234.5678"}) {
        EXPECT_EQ(Price::parse(s)->to_string(), s);
    }
}

}  // namespace
}  // namespace bistlab
