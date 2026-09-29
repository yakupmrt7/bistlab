// Proves the hot path of the fast engines performs no heap allocation: everything is sized in the
// constructor (order pool, id map, level stores), so processing commands - including matching,
// sweeps, FOK checks, self-trade prevention, replace re-entry and capacity rejects - never calls
// operator new. Two flavours: with a warm-up phase first (the usual claim) and from a completely
// cold engine (stronger: preallocation, not warm-up, is what prevents allocation).

#include <gtest/gtest.h>

#include <vector>

#include "alloc_counter.hpp"
#include "bistlab/matching/fast_engine.hpp"
#include "bistlab/testing/command_generator.hpp"

namespace bistlab::testing {
namespace {

// A sink with no allocation: it only counts.
struct CountSink {
    std::uint64_t events = 0;
    void operator()(const matching::Event&) { ++events; }
};

// The counter itself must work, or "0 allocations" proves nothing.
TEST(AllocationCounter, DetectsAllocationsInsideScopeOnly) {
    void* outside = ::operator new(16);  // not counted: no scope alive
    const AllocationScope scope;
    EXPECT_EQ(scope.allocations(), 0U);
    // Explicit operator new/delete calls (not new-expressions) cannot be elided by the optimizer,
    // which would otherwise remove an unused new/delete pair in release builds.
    void* p = ::operator new(16);
    EXPECT_EQ(scope.allocations(), 1U);
    ::operator delete(p);
    EXPECT_EQ(scope.deallocations(), 1U);
    ::operator delete(outside);  // freeing memory allocated outside the scope is still counted
    EXPECT_EQ(scope.deallocations(), 2U);
}

TEST(AllocationCounter, SnapshotIsNotHotPathAndIsDetectedAsAllocating) {
    matching::LadderEngine engine(fuzz_config(*find_profile("balanced")));
    CountSink sink;
    for (const matching::Command& c : generate_stream(*find_profile("balanced"), 1, 2000))
        engine.process(c, sink);
    const AllocationScope scope;
    const matching::BookSnapshot snap = engine.snapshot();
    EXPECT_GT(scope.allocations(), 0U) << "snapshot() builds vectors; the counter must see that";
    EXPECT_FALSE(snap.bids.empty() && snap.asks.empty());
}

template <class E>
class HotPathAllocations : public ::testing::Test {};
using EngineTypes = ::testing::Types<matching::SortedVectorEngine, matching::LadderEngine>;
TYPED_TEST_SUITE(HotPathAllocations, EngineTypes);

std::vector<const GeneratorProfile*> all_profiles() {
    std::vector<const GeneratorProfile*> out;
    for (const GeneratorProfile& p : fuzz_profiles())
        out.push_back(&p);
    for (const GeneratorProfile& p : bench_profiles())
        out.push_back(&p);
    return out;
}

TYPED_TEST(HotPathAllocations, NoAllocationAfterWarmUp) {
    for (const GeneratorProfile* profile : all_profiles()) {
        // Streams and engine are prepared outside the counted region.
        const std::vector<matching::Command> commands = generate_stream(*profile, 77, 30'000);
        TypeParam engine(fuzz_config(*profile));
        CountSink sink;
        constexpr std::size_t kWarmUp = 10'000;
        for (std::size_t i = 0; i < kWarmUp; ++i)
            engine.process(commands[i], sink);

        const AllocationScope scope;
        for (std::size_t i = kWarmUp; i < commands.size(); ++i)
            engine.process(commands[i], sink);
        EXPECT_EQ(scope.allocations(), 0U) << profile->name;
        EXPECT_EQ(scope.deallocations(), 0U) << profile->name;
        EXPECT_GT(sink.events, 0U);
    }
}

TYPED_TEST(HotPathAllocations, NoAllocationFromAColdEngine) {
    for (const GeneratorProfile* profile : all_profiles()) {
        const std::vector<matching::Command> commands = generate_stream(*profile, 78, 20'000);
        TypeParam engine(fuzz_config(*profile));
        CountSink sink;

        const AllocationScope scope;
        for (const matching::Command& c : commands)
            engine.process(c, sink);
        EXPECT_EQ(scope.allocations(), 0U) << profile->name;
        EXPECT_EQ(scope.deallocations(), 0U) << profile->name;
    }
}

// The book is driven to its capacity limit and held there: no growth is possible or attempted.
TYPED_TEST(HotPathAllocations, NoAllocationWhileFullAtCapacity) {
    const GeneratorProfile& profile = *find_profile("capacity-pressure");
    const std::vector<matching::Command> commands = generate_stream(profile, 5, 50'000);
    TypeParam engine(fuzz_config(profile));
    std::uint64_t capacity_rejects = 0;
    const AllocationScope scope;
    for (const matching::Command& c : commands) {
        engine.process(c, [&](const matching::Event& e) {
            if (e.type == matching::EventType::Rejected &&
                e.reject == matching::RejectReason::CapacityExceeded) {
                ++capacity_rejects;
            }
        });
    }
    EXPECT_EQ(scope.allocations(), 0U);
    EXPECT_GT(capacity_rejects, 100U) << "the test must actually exercise the full-book path";
}

// clear() and copying a warm engine over another engine of the same config (used by the
// benchmarks to restore state each iteration) must not allocate either.
TYPED_TEST(HotPathAllocations, ClearAndCopyAssignDoNotAllocate) {
    const GeneratorProfile& profile = *find_profile("bench-add-heavy");
    const std::vector<matching::Command> commands = generate_stream(profile, 9, 15'000);
    TypeParam warm(fuzz_config(profile));
    CountSink sink;
    for (const matching::Command& c : commands)
        warm.process(c, sink);

    TypeParam engine(fuzz_config(profile));
    const AllocationScope scope;
    engine = warm;
    engine.clear();
    engine = warm;
    EXPECT_EQ(scope.allocations(), 0U);
    EXPECT_EQ(engine.snapshot(), warm.snapshot());
}

}  // namespace
}  // namespace bistlab::testing
