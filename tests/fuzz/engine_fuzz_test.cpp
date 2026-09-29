// Differential fuzz of every fast engine against the reference engine. Sizes are modest by
// default so sanitizer builds stay quick; scale up with
//   BISTLAB_FUZZ_SEEDS=<n> BISTLAB_FUZZ_COMMANDS=<n> ctest -R EngineFuzz
// or use tools/fuzz_engine (scripts/run_fuzz.sh) for millions of commands.

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>

#include "bistlab/matching/fast_engine.hpp"
#include "bistlab/testing/fuzz_harness.hpp"

namespace bistlab::testing {
namespace {

std::uint64_t env_u64(const char* name, std::uint64_t fallback) {
    const char* v = std::getenv(name);
    return v != nullptr ? std::strtoull(v, nullptr, 10) : fallback;
}

template <class E>
class EngineFuzz : public ::testing::Test {};

using EngineTypes = ::testing::Types<matching::SortedVectorEngine, matching::LadderEngine>;
TYPED_TEST_SUITE(EngineFuzz, EngineTypes);

TYPED_TEST(EngineFuzz, MatchesReferenceOnEveryProfile) {
    const std::uint64_t seeds = env_u64("BISTLAB_FUZZ_SEEDS", 2);
    const std::uint64_t commands = env_u64("BISTLAB_FUZZ_COMMANDS", 8000);
    for (const GeneratorProfile& profile : fuzz_profiles()) {
        for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
            const FuzzResult r = fuzz_compare<TypeParam>(profile, seed, commands);
            ASSERT_TRUE(r.ok) << r.failure;
            EXPECT_EQ(r.commands, commands);
        }
    }
}

// Snapshot after every single command: catches transient state bugs a sparse checkpoint could
// miss (e.g. a level that is left behind and cleaned up by a later command).
TYPED_TEST(EngineFuzz, SnapshotsAgreeAfterEveryCommand) {
    for (const char* name : {"crossing-heavy", "self-trade-heavy", "capacity-pressure"}) {
        const FuzzResult r = fuzz_compare<TypeParam>(*find_profile(name), 5, 3000, 1);
        ASSERT_TRUE(r.ok) << r.failure;
    }
}

}  // namespace
}  // namespace bistlab::testing
