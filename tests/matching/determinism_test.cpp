// Determinism (docs/design/matching-semantics.md §12): the same command stream must produce
// byte-identical event output, run after run, engine after engine, and platform after platform.

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <vector>

#include "bistlab/matching/event_io.hpp"
#include "bistlab/matching/fast_engine.hpp"
#include "bistlab/matching/reference_engine.hpp"
#include "bistlab/testing/command_generator.hpp"

namespace bistlab::matching {
namespace {

using bistlab::testing::find_profile;
using bistlab::testing::fuzz_config;
using bistlab::testing::generate_stream;
using bistlab::testing::GeneratorProfile;

template <class E>
std::vector<std::uint8_t> run_and_serialize(const GeneratorProfile& profile,
                                            const std::vector<Command>& commands) {
    E engine(fuzz_config(profile));
    std::vector<std::uint8_t> bytes;
    for (const Command& c : commands) {
        engine.process(c, [&](const Event& e) { serialize(e, bytes); });
    }
    return bytes;
}

std::vector<std::uint8_t> serialize_commands(const std::vector<Command>& commands) {
    std::vector<std::uint8_t> bytes;
    for (const Command& c : commands)
        serialize(c, bytes);
    return bytes;
}

template <class E>
class Determinism : public ::testing::Test {};

using EngineTypes = ::testing::Types<ReferenceEngine, SortedVectorEngine, LadderEngine>;
TYPED_TEST_SUITE(Determinism, EngineTypes);

TYPED_TEST(Determinism, SameInputGivesByteIdenticalOutput) {
    for (const GeneratorProfile& profile : bistlab::testing::fuzz_profiles()) {
        const std::vector<Command> commands = generate_stream(profile, 42, 5000);
        const auto first = run_and_serialize<TypeParam>(profile, commands);
        const auto second = run_and_serialize<TypeParam>(profile, commands);
        ASSERT_FALSE(first.empty());
        EXPECT_EQ(first, second) << profile.name;
    }
}

TYPED_TEST(Determinism, StreamGenerationIsDeterministic) {
    const GeneratorProfile& profile = *find_profile("balanced");
    EXPECT_EQ(generate_stream(profile, 5, 3000), generate_stream(profile, 5, 3000));
    EXPECT_NE(generate_stream(profile, 5, 3000), generate_stream(profile, 6, 3000));
}

TYPED_TEST(Determinism, EngineOutputMatchesReferenceBytes) {
    for (const GeneratorProfile& profile : bistlab::testing::fuzz_profiles()) {
        const std::vector<Command> commands = generate_stream(profile, 9, 5000);
        EXPECT_EQ(run_and_serialize<TypeParam>(profile, commands),
                  run_and_serialize<ReferenceEngine>(profile, commands))
            << profile.name;
    }
}

// Golden digests pin the generator (portable RNG) and the engine semantics across compilers and
// platforms. If semantics change on purpose, update docs/design/matching-semantics.md and these.
struct Golden {
    const char* profile;
    std::uint64_t command_digest;
    std::uint64_t event_digest;
};
constexpr std::uint64_t kGoldenSeed = 1;
constexpr std::uint64_t kGoldenCommands = 20000;
constexpr std::array<Golden, 7> kGolden{{
    {"balanced", 0x38f7b9c335bab688ULL, 0x4dae6e85fc98e9e9ULL},
    {"crossing-heavy", 0x402924ed8529b17fULL, 0x1be87f5d9ca2cddfULL},
    {"cancel-heavy", 0xb8794274f765e849ULL, 0x9786547f412e0c53ULL},
    {"sweep-heavy", 0xfdf4df5cb7ba3cf0ULL, 0xd7e6b034b37a010cULL},
    {"self-trade-heavy", 0x9029bd1a9798c4adULL, 0x57e7fd9035dd64a2ULL},
    {"capacity-pressure", 0x11b3f241107b4b1dULL, 0xa34f76f811a2aa5aULL},
    {"invalid-heavy", 0xf58f9fb01b240dd3ULL, 0x66261e759175af40ULL},
}};

TYPED_TEST(Determinism, GoldenDigests) {
    for (const Golden& g : kGolden) {
        const GeneratorProfile& profile = *find_profile(g.profile);
        const std::vector<Command> commands =
            generate_stream(profile, kGoldenSeed, kGoldenCommands);
        const std::uint64_t cmd_digest = fnv1a64(serialize_commands(commands));
        const std::uint64_t evt_digest = fnv1a64(run_and_serialize<TypeParam>(profile, commands));
        EXPECT_EQ(cmd_digest, g.command_digest)
            << g.profile << " command digest is 0x" << std::hex << cmd_digest;
        EXPECT_EQ(evt_digest, g.event_digest)
            << g.profile << " event digest is 0x" << std::hex << evt_digest;
    }
}

}  // namespace
}  // namespace bistlab::matching
