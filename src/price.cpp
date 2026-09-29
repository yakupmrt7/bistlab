#include "bistlab/core/price.hpp"

#include <cstddef>
#include <limits>

namespace bistlab {

std::optional<Price> Price::parse(std::string_view text) {
    constexpr auto kMax = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());

    std::size_t i = 0;
    std::uint64_t whole = 0;
    const std::size_t whole_start = i;
    for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i) {
        const auto digit = static_cast<std::uint64_t>(text[i] - '0');
        if (whole > (kMax - digit) / 10)
            return std::nullopt;
        whole = whole * 10 + digit;
    }
    if (i == whole_start)
        return std::nullopt;  // needs at least one integer digit

    std::uint64_t frac = 0;
    int frac_digits = 0;
    if (i < text.size() && text[i] == '.') {
        ++i;
        const std::size_t frac_start = i;
        for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i) {
            if (++frac_digits > kDecimals)
                return std::nullopt;
            frac = frac * 10 + static_cast<std::uint64_t>(text[i] - '0');
        }
        if (i == frac_start)
            return std::nullopt;  // "1." is malformed
    }
    if (i != text.size())
        return std::nullopt;

    for (int d = frac_digits; d < kDecimals; ++d)
        frac *= 10;

    const auto scale = static_cast<std::uint64_t>(kScale);
    if (whole > (kMax - frac) / scale)
        return std::nullopt;
    return Price::from_raw(static_cast<std::int64_t>(whole * scale + frac));
}

std::string Price::to_string() const {
    const bool negative = raw_ < 0;
    // Negate in unsigned arithmetic so INT64_MIN is well defined.
    const std::uint64_t mag =
        negative ? (~static_cast<std::uint64_t>(raw_) + 1) : static_cast<std::uint64_t>(raw_);
    const auto scale = static_cast<std::uint64_t>(kScale);

    std::string out;
    if (negative)
        out.push_back('-');
    out += std::to_string(mag / scale);
    out.push_back('.');
    const std::string frac = std::to_string(mag % scale);
    out.append(static_cast<std::size_t>(kDecimals) - frac.size(), '0');
    out += frac;
    return out;
}

}  // namespace bistlab
