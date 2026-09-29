#pragma once

#include <cassert>
#include <compare>
#include <cstdint>

namespace bistlab {

// Order/trade quantity in whole units (shares/lots), unsigned 64-bit. Subtraction has a
// precondition (minuend >= subtrahend) that is asserted in debug builds; the matching engines
// only ever subtract a quantity from a larger-or-equal one.
class Quantity {
public:
    constexpr Quantity() = default;

    static constexpr Quantity from_raw(std::uint64_t raw) { return Quantity{raw}; }
    [[nodiscard]] constexpr std::uint64_t raw() const { return raw_; }
    [[nodiscard]] constexpr bool is_zero() const { return raw_ == 0; }

    friend constexpr auto operator<=>(Quantity, Quantity) = default;

    friend constexpr Quantity operator+(Quantity a, Quantity b) {
        return Quantity{a.raw_ + b.raw_};
    }
    friend constexpr Quantity operator-(Quantity a, Quantity b) {
        assert(a.raw_ >= b.raw_ && "Quantity underflow");
        return Quantity{a.raw_ - b.raw_};
    }
    constexpr Quantity& operator+=(Quantity o) {
        raw_ += o.raw_;
        return *this;
    }
    constexpr Quantity& operator-=(Quantity o) {
        assert(raw_ >= o.raw_ && "Quantity underflow");
        raw_ -= o.raw_;
        return *this;
    }

    static constexpr Quantity min(Quantity a, Quantity b) { return a < b ? a : b; }

private:
    explicit constexpr Quantity(std::uint64_t raw) : raw_(raw) {}
    std::uint64_t raw_ = 0;
};

}  // namespace bistlab
