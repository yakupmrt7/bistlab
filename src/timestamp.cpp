#include "bistlab/core/timestamp.hpp"

#include <array>
#include <cstdio>

namespace bistlab {
namespace {

constexpr std::int64_t kNsPerSecond = 1'000'000'000;
constexpr std::int64_t kSecondsPerDay = 86'400;

// Floor division/modulo, correct for negative numerators (instants before 1970).
constexpr std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        --q;
    return q;
}
constexpr std::int64_t floor_mod(std::int64_t a, std::int64_t b) {
    return a - floor_div(a, b) * b;
}

// Days since 1970-01-01 -> proleptic Gregorian civil date (H. Hinnant's public-domain algorithm).
void civil_from_days(std::int64_t z, int& year, unsigned& month, unsigned& day) {
    z += 719468;
    const std::int64_t era = floor_div(z, 146097);
    const auto doe = static_cast<unsigned>(z - era * 146097);                    // [0, 146096]
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;  // [0, 399]
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);  // [0, 365]
    const unsigned mp = (5 * doy + 2) / 153;                       // [0, 11]
    day = doy - (153 * mp + 2) / 5 + 1;                            // [1, 31]
    month = mp < 10 ? mp + 3 : mp - 9;                             // [1, 12]
    year = static_cast<int>(y + (month <= 2 ? 1 : 0));
}

}  // namespace

CivilTime to_civil(Timestamp t, UtcOffset offset) {
    const std::int64_t local_ns = t.unix_ns() + offset.seconds.count() * kNsPerSecond;
    const std::int64_t secs = floor_div(local_ns, kNsPerSecond);
    const std::int64_t days = floor_div(secs, kSecondsPerDay);
    const std::int64_t sod = floor_mod(secs, kSecondsPerDay);

    CivilTime c;
    civil_from_days(days, c.year, c.month, c.day);
    c.hour = static_cast<unsigned>(sod / 3600);
    c.minute = static_cast<unsigned>((sod % 3600) / 60);
    c.second = static_cast<unsigned>(sod % 60);
    c.nanosecond = static_cast<unsigned>(floor_mod(local_ns, kNsPerSecond));
    return c;
}

std::string format_iso8601(Timestamp t, UtcOffset offset) {
    const CivilTime c = to_civil(t, offset);
    const std::int64_t off = offset.seconds.count();
    const char sign = off < 0 ? '-' : '+';
    const std::int64_t abs_off = off < 0 ? -off : off;

    std::array<char, 64> buf{};
    const int n =
        std::snprintf(buf.data(), buf.size(), "%04d-%02u-%02uT%02u:%02u:%02u.%09u%c%02d:%02d",
                      c.year, c.month, c.day, c.hour, c.minute, c.second, c.nanosecond, sign,
                      static_cast<int>(abs_off / 3600), static_cast<int>((abs_off % 3600) / 60));
    return {buf.data(), static_cast<std::size_t>(n)};
}

}  // namespace bistlab
