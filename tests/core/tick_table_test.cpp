#include "bistlab/core/tick_table.hpp"

#include <gtest/gtest.h>

namespace bistlab {
namespace {

Price P(const char* s) {
    return *Price::parse(s);
}

// Test-only table (not a BIST tick table): 0.01 in [1, 10), 0.05 in [10, 50), 0.25 from 50.
TickTable three_band() {
    auto t = TickTable::create({{P("1"), P("0.01")}, {P("10"), P("0.05")}, {P("50"), P("0.25")}});
    return *std::move(t);
}

TEST(TickTable, UniformValidity) {
    const auto t = TickTable::uniform(P("0.01"));
    EXPECT_EQ(t.lowest(), P("0.01"));
    EXPECT_TRUE(t.is_valid(P("0.01")));
    EXPECT_TRUE(t.is_valid(P("12.34")));
    EXPECT_FALSE(t.is_valid(P("12.345")));
    EXPECT_FALSE(t.is_valid(P("0.005")));
    EXPECT_FALSE(t.is_valid(P("0")));
    EXPECT_FALSE(t.is_valid(Price::from_raw(-100)));
}

TEST(TickTable, UniformIndexing) {
    const auto t = TickTable::uniform(P("0.01"));
    EXPECT_EQ(t.index_of(P("0.01")), 0);
    EXPECT_EQ(t.index_of(P("0.02")), 1);
    EXPECT_EQ(t.index_of(P("1.00")), 99);
    EXPECT_EQ(t.price_at(0), P("0.01"));
    EXPECT_EQ(t.price_at(99), P("1.00"));
}

TEST(TickTable, BandValidity) {
    const auto t = three_band();
    EXPECT_FALSE(t.is_valid(P("0.99")));  // below lowest
    EXPECT_TRUE(t.is_valid(P("9.99")));
    EXPECT_TRUE(t.is_valid(P("10.00")));
    EXPECT_FALSE(t.is_valid(P("10.01")));  // 0.05 tick above 10
    EXPECT_TRUE(t.is_valid(P("10.05")));
    EXPECT_TRUE(t.is_valid(P("49.95")));
    EXPECT_FALSE(t.is_valid(P("49.99")));
    EXPECT_TRUE(t.is_valid(P("50.00")));
    EXPECT_FALSE(t.is_valid(P("50.05")));
    EXPECT_TRUE(t.is_valid(P("50.25")));
}

TEST(TickTable, TickAt) {
    const auto t = three_band();
    EXPECT_EQ(t.tick_at(P("1")), P("0.01"));
    EXPECT_EQ(t.tick_at(P("9.99")), P("0.01"));
    EXPECT_EQ(t.tick_at(P("10")), P("0.05"));
    EXPECT_EQ(t.tick_at(P("49.95")), P("0.05"));
    EXPECT_EQ(t.tick_at(P("50")), P("0.25"));
    EXPECT_EQ(t.tick_at(P("500")), P("0.25"));
}

TEST(TickTable, IndexIsDenseAcrossBandBoundaries) {
    const auto t = three_band();
    EXPECT_EQ(t.index_of(P("1.00")), 0);
    EXPECT_EQ(t.index_of(P("9.99")), 899);
    EXPECT_EQ(t.index_of(P("10.00")), 900);  // first price of band 2 follows 9.99 directly
    EXPECT_EQ(t.index_of(P("10.05")), 901);
    EXPECT_EQ(t.index_of(P("49.95")), 900 + 799);
    EXPECT_EQ(t.index_of(P("50.00")), 900 + 800);
    EXPECT_EQ(t.index_of(P("50.25")), 900 + 801);
}

TEST(TickTable, IndexPriceRoundTripOverWholeRange) {
    const auto t = three_band();
    const std::int64_t last = t.index_of(P("120.00"));
    Price prev = t.price_at(0);
    for (std::int64_t i = 0; i <= last; ++i) {
        const Price p = t.price_at(i);
        ASSERT_TRUE(t.is_valid(p)) << i;
        ASSERT_EQ(t.index_of(p), i);
        if (i > 0) {
            ASSERT_GT(p, prev);
        }
        prev = p;
    }
}

TEST(TickTable, ValidPricesAreExactlyTheLattice) {
    // Exhaustive check on a small range: is_valid(p) <=> p is some price_at(i).
    const auto t = three_band();
    const std::int64_t last = t.index_of(P("60.00"));
    std::int64_t next_idx = 0;
    for (std::int64_t raw = P("0.50").raw(); raw <= P("60.00").raw(); raw += 100) {
        const Price p = Price::from_raw(raw);
        const bool on_lattice = next_idx <= last && t.price_at(next_idx) == p;
        EXPECT_EQ(t.is_valid(p), on_lattice) << p.to_string();
        if (on_lattice)
            ++next_idx;
    }
}

TEST(TickTable, CreateRejectsInvalidBands) {
    EXPECT_FALSE(TickTable::create({}).has_value());
    EXPECT_FALSE(TickTable::create({{P("1"), P("0")}}).has_value());         // zero tick
    EXPECT_FALSE(TickTable::create({{P("0"), P("0.01")}}).has_value());      // non-positive start
    EXPECT_FALSE(TickTable::create({{P("1.005"), P("0.01")}}).has_value());  // start off own tick
    EXPECT_FALSE(
        TickTable::create({{P("10"), P("0.01")}, {P("5"), P("0.05")}}).has_value());  // order
    EXPECT_FALSE(
        TickTable::create({{P("10"), P("0.01")}, {P("10"), P("0.05")}}).has_value());  // dup
    // Band start not a multiple of the previous band's tick.
    EXPECT_FALSE(TickTable::create({{P("1"), P("0.10")}, {P("1.05"), P("0.05")}}).has_value());
}

}  // namespace
}  // namespace bistlab
