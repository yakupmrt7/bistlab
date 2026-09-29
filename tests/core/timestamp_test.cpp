#include "bistlab/core/timestamp.hpp"

#include <gtest/gtest.h>

namespace bistlab {
namespace {

using std::chrono::hours;
using std::chrono::nanoseconds;
using std::chrono::seconds;

constexpr std::int64_t kNs = 1'000'000'000;

TEST(Timestamp, DefaultIsEpoch) {
    EXPECT_EQ(Timestamp{}.unix_ns(), 0);
}

TEST(Timestamp, ArithmeticAndOrdering) {
    const Timestamp a = Timestamp::from_unix_ns(1'000);
    const Timestamp b = a + nanoseconds{500};
    EXPECT_EQ(b.unix_ns(), 1'500);
    EXPECT_EQ(b - a, nanoseconds{500});
    EXPECT_EQ(a - b, nanoseconds{-500});
    EXPECT_EQ((b - nanoseconds{500}), a);
    EXPECT_LT(a, b);
}

TEST(Timestamp, UnixEpochCivil) {
    const CivilTime c = to_civil(Timestamp{}, kUtc);
    EXPECT_EQ(c, (CivilTime{1970, 1, 1, 0, 0, 0, 0}));
    EXPECT_EQ(format_iso8601(Timestamp{}, kUtc), "1970-01-01T00:00:00.000000000+00:00");
}

TEST(Timestamp, KnownInstant) {
    // 1'700'000'000 s = 2023-11-14T22:13:20Z (well-known value).
    const Timestamp t = Timestamp::from_unix_ns(1'700'000'000 * kNs + 123'456'789);
    EXPECT_EQ(format_iso8601(t, kUtc), "2023-11-14T22:13:20.123456789+00:00");
}

TEST(Timestamp, IstanbulIsUtcPlusThreeAtTheEdge) {
    const Timestamp t = Timestamp::from_unix_ns(1'700'000'000 * kNs);
    // 22:13:20Z + 3h crosses midnight into the next civil day.
    EXPECT_EQ(format_iso8601(t, kIstanbulOffset), "2023-11-15T01:13:20.000000000+03:00");
    EXPECT_EQ(kIstanbulOffset.seconds, hours{3});
    // Internal value is untouched by formatting: the stored instant is UTC.
    EXPECT_EQ(t.unix_ns(), 1'700'000'000 * kNs);
}

TEST(Timestamp, NegativeOffsetFormatting) {
    const Timestamp t = Timestamp::from_unix_ns(1'700'000'000 * kNs);
    EXPECT_EQ(format_iso8601(t, UtcOffset{-hours{5} - std::chrono::minutes{30}}),
              "2023-11-14T16:43:20.000000000-05:30");
}

TEST(Timestamp, LeapDay) {
    // 2024-02-29T12:00:00Z = 1'709'208'000 s.
    const CivilTime c = to_civil(Timestamp::from_unix_ns(1'709'208'000 * kNs), kUtc);
    EXPECT_EQ(c, (CivilTime{2024, 2, 29, 12, 0, 0, 0}));
}

TEST(Timestamp, BeforeEpochUsesFloorSemantics) {
    // One nanosecond before the epoch is 1969-12-31T23:59:59.999999999Z.
    const CivilTime c = to_civil(Timestamp::from_unix_ns(-1), kUtc);
    EXPECT_EQ(c, (CivilTime{1969, 12, 31, 23, 59, 59, 999'999'999}));
}

TEST(Timestamp, CivilDateAdvancesOnePerDay) {
    // Walk ~550 years of days (the int64-ns range is about +-292 years) across leap boundaries.
    CivilTime prev = to_civil(Timestamp::from_unix_ns(std::int64_t{-100'000} * 86'400 * kNs), kUtc);
    for (int d = -99'999; d < 100'000; d += 1) {
        const CivilTime c =
            to_civil(Timestamp::from_unix_ns(static_cast<std::int64_t>(d) * 86'400 * kNs), kUtc);
        const bool next_day =
            (c.year == prev.year && c.month == prev.month && c.day == prev.day + 1);
        const bool next_month = (c.year == prev.year && c.month == prev.month + 1 && c.day == 1);
        const bool next_year = (c.year == prev.year + 1 && c.month == 1 && c.day == 1);
        ASSERT_TRUE(next_day || next_month || next_year) << "day offset " << d;
        prev = c;
    }
}

}  // namespace
}  // namespace bistlab
