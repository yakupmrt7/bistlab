#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bistlab {

// Fixed-point price: raw = price * 10^kDecimals, stored as int64. There is no floating point
// anywhere in the price path; decimal text is parsed and printed with integer arithmetic only.
//
// kDecimals = 4 is a repo-internal choice wide enough for the test tick tables, not a statement
// about BIST price precision. TODO(verify): BIST price decimals / tick table from the official
// spec.
class Price {
public:
    static constexpr int kDecimals = 4;
    static constexpr std::int64_t kScale = 10'000;

    constexpr Price() = default;

    static constexpr Price from_raw(std::int64_t raw) { return Price{raw}; }
    [[nodiscard]] constexpr std::int64_t raw() const { return raw_; }

    // Parses non-negative decimal text: "12", "12.3", "12.3400". At most kDecimals fractional
    // digits, no sign, no exponent, no whitespace. Returns nullopt on malformed input or overflow.
    static std::optional<Price> parse(std::string_view text);

    // Always prints kDecimals fractional digits, e.g. "12.3400", "-0.0100".
    [[nodiscard]] std::string to_string() const;

    friend constexpr auto operator<=>(Price, Price) = default;

    // Unchecked int64 arithmetic; callers stay within the configured price range.
    friend constexpr Price operator+(Price a, Price b) { return Price{a.raw_ + b.raw_}; }
    friend constexpr Price operator-(Price a, Price b) { return Price{a.raw_ - b.raw_}; }

private:
    explicit constexpr Price(std::int64_t raw) : raw_(raw) {}
    std::int64_t raw_ = 0;
};

}  // namespace bistlab
