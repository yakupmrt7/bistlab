#pragma once

#include <array>
#include <cstdint>

namespace bistlab::testing {

// xoshiro256** seeded with splitmix64. Implemented here instead of using <random> because the
// standard distributions are implementation-defined; fuzz streams and golden digests must be
// identical on every compiler and platform.
class Rng {
public:
    explicit Rng(std::uint64_t seed) {
        for (std::uint64_t& s : state_)
            s = splitmix64(seed);
    }

    std::uint64_t next_u64() {
        const std::uint64_t result = rotl(state_[1] * 5, 7) * 9;
        const std::uint64_t t = state_[1] << 17;
        state_[2] ^= state_[0];
        state_[3] ^= state_[1];
        state_[1] ^= state_[2];
        state_[0] ^= state_[3];
        state_[2] ^= t;
        state_[3] = rotl(state_[3], 45);
        return result;
    }

    // Uniform-ish in [0, n); n must be > 0. Uses modulo, so it has a negligible bias for the
    // small n used here, but is exactly reproducible.
    std::uint64_t below(std::uint64_t n) { return next_u64() % n; }

    // True with probability pct/100.
    bool chance_pct(std::uint64_t pct) { return below(100) < pct; }

private:
    static std::uint64_t rotl(std::uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
    static std::uint64_t splitmix64(std::uint64_t& x) {
        std::uint64_t z = (x += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    std::array<std::uint64_t, 4> state_{};
};

}  // namespace bistlab::testing
