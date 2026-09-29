#pragma once

#include <chrono>
#include <compare>
#include <cstdint>
#include <string>

namespace bistlab {

// An instant in UTC as nanoseconds since the Unix epoch (1970-01-01T00:00:00Z), int64.
// All internal state is UTC. Local time (BIST is Europe/Istanbul) exists only at the edges:
// to_civil()/format_iso8601() below, used for display and for parsing/printing external data.
class Timestamp {
public:
    constexpr Timestamp() = default;

    static constexpr Timestamp from_unix_ns(std::int64_t ns) { return Timestamp{ns}; }
    [[nodiscard]] constexpr std::int64_t unix_ns() const { return ns_; }

    friend constexpr auto operator<=>(Timestamp, Timestamp) = default;

    friend constexpr Timestamp operator+(Timestamp t, std::chrono::nanoseconds d) {
        return Timestamp{t.ns_ + d.count()};
    }
    friend constexpr Timestamp operator-(Timestamp t, std::chrono::nanoseconds d) {
        return Timestamp{t.ns_ - d.count()};
    }
    friend constexpr std::chrono::nanoseconds operator-(Timestamp a, Timestamp b) {
        return std::chrono::nanoseconds{a.ns_ - b.ns_};
    }

private:
    explicit constexpr Timestamp(std::int64_t ns) : ns_(ns) {}
    std::int64_t ns_ = 0;
};

// Fixed offset from UTC. A fixed offset is not a time zone: it has no DST or history.
struct UtcOffset {
    std::chrono::seconds seconds{0};
    friend constexpr bool operator==(UtcOffset, UtcOffset) = default;
};

inline constexpr UtcOffset kUtc{std::chrono::seconds{0}};
// Europe/Istanbul as a fixed +03:00. TODO(verify): only valid for instants after Turkey moved to
// permanent UTC+3 (2016); earlier instants had DST and need a tz database. Edge display only.
inline constexpr UtcOffset kIstanbulOffset{std::chrono::hours{3}};

struct CivilTime {
    int year = 1970;
    unsigned month = 1;   // 1..12
    unsigned day = 1;     // 1..31
    unsigned hour = 0;    // 0..23
    unsigned minute = 0;  // 0..59
    unsigned second = 0;  // 0..59
    unsigned nanosecond = 0;
    friend constexpr bool operator==(const CivilTime&, const CivilTime&) = default;
};

// Wall-clock fields of `t` in the given fixed offset (proleptic Gregorian calendar).
CivilTime to_civil(Timestamp t, UtcOffset offset);
// "2023-11-15T01:13:20.000000000+03:00" (offset 0 prints "+00:00").
std::string format_iso8601(Timestamp t, UtcOffset offset);

}  // namespace bistlab
