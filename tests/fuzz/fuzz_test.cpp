#include <gtest/gtest.h>

#include <algorithm>
#include <thread>
#include <vector>

#include "bistlab/matching/event_io.hpp"
#include "bistlab/matching/reference_engine.hpp"
#include "bistlab/testing/fuzz_harness.hpp"
#include "faulty_engine.hpp"

namespace bistlab::testing {
namespace {

using matching::CancelReason;
using matching::EventType;
using matching::RejectReason;

// Sanity: the oracle compared with itself passes on every profile. This validates the harness
// plumbing (seq/ts/crossed/capacity properties) and that generated streams are well-formed.
TEST(FuzzHarness, ReferenceAgainstItselfPasses) {
    for (const GeneratorProfile& profile : fuzz_profiles()) {
        for (std::uint64_t seed = 1; seed <= 3; ++seed) {
            const FuzzResult r = fuzz_compare<matching::ReferenceEngine>(profile, seed, 4000);
            EXPECT_TRUE(r.ok) << r.failure;
            EXPECT_EQ(r.commands, 4000U);
        }
    }
}

// The generator must actually reach every interesting behaviour, or the fuzz proves little.
TEST(FuzzHarness, GeneratedStreamsCoverAllEventKindsAndReasons) {
    FuzzResult total;
    for (const GeneratorProfile& profile : fuzz_profiles()) {
        const FuzzResult r = fuzz_compare<matching::ReferenceEngine>(profile, 7, 20000);
        ASSERT_TRUE(r.ok) << r.failure;
        for (std::size_t i = 0; i < total.event_counts.size(); ++i)
            total.event_counts[i] += r.event_counts[i];
        for (std::size_t i = 0; i < total.reject_counts.size(); ++i)
            total.reject_counts[i] += r.reject_counts[i];
        for (std::size_t i = 0; i < total.cancel_counts.size(); ++i)
            total.cancel_counts[i] += r.cancel_counts[i];
    }
    for (const EventType t : {EventType::Accepted, EventType::Rejected, EventType::Trade,
                              EventType::Canceled, EventType::Replaced}) {
        EXPECT_GT(total.event_counts[static_cast<std::size_t>(t)], 100U) << matching::to_string(t);
    }
    for (const RejectReason r : {RejectReason::InvalidOrderId, RejectReason::InvalidQuantity,
                                 RejectReason::InvalidPrice, RejectReason::DuplicateOrderId,
                                 RejectReason::CapacityExceeded, RejectReason::UnknownOrder}) {
        EXPECT_GT(total.reject_counts[static_cast<std::size_t>(r)], 10U) << matching::to_string(r);
    }
    for (const CancelReason r : {CancelReason::UserRequested, CancelReason::Unfilled,
                                 CancelReason::FokUnfillable, CancelReason::SelfTradePrevented}) {
        EXPECT_GT(total.cancel_counts[static_cast<std::size_t>(r)], 10U) << matching::to_string(r);
    }
}

// Benchmark profiles promise streams without invalid commands and a book that stays populated.
// (A first draft of bench-cancel-heavy drained the book and produced 33% rejects.)
TEST(GeneratorProfiles, BenchProfilesHaveNoRejectsAndKeepTheBookPopulated) {
    for (const GeneratorProfile& profile : bench_profiles()) {
        const matching::BookConfig config = fuzz_config(profile);
        matching::ReferenceEngine ref(config);
        CommandGenerator gen(profile, config, 3);
        std::uint64_t rejects = 0;
        for (int i = 0; i < 12000; ++i) {
            ref.process(gen.next(ref), [&](const matching::Event& e) {
                if (e.type == EventType::Rejected)
                    ++rejects;
            });
        }
        EXPECT_EQ(rejects, 0U) << profile.name;
        EXPECT_GT(ref.resting_count(), 100U) << profile.name;
    }
}

// Mutation tests of the harness: each injected bug must be caught.
template <Fault F>
void expect_fault_detected() {
    bool detected = false;
    for (const GeneratorProfile& profile : fuzz_profiles()) {
        const FuzzResult r = fuzz_compare<FaultyEngine<F>>(profile, 11, 3000);
        if (!r.ok) {
            detected = true;
            EXPECT_NE(r.failure.find("seed=11"), std::string::npos) << "failure must name the seed";
            EXPECT_NE(r.failure.find("recent commands"), std::string::npos);
            break;
        }
    }
    EXPECT_TRUE(detected);
}

TEST(FuzzHarness, DetectsWrongTradePrice) {
    expect_fault_detected<Fault::TradePriceOffByOneTick>();
}
TEST(FuzzHarness, DetectsMissingCancelEvent) {
    expect_fault_detected<Fault::DropUserCancelEvent>();
}
TEST(FuzzHarness, DetectsWrongRejectReason) {
    expect_fault_detected<Fault::WrongRejectReason>();
}
TEST(FuzzHarness, DetectsSequenceGap) {
    expect_fault_detected<Fault::SequenceSkip>();
}
TEST(FuzzHarness, DetectsStateOnlyQuantityDrift) {
    expect_fault_detected<Fault::SnapshotQuantityDrift>();
}
TEST(FuzzHarness, DetectsStateOnlyQueueOrderBug) {
    expect_fault_detected<Fault::SnapshotQueueSwap>();
}

// Engines share no global state: running seeds concurrently must not race (meaningful under TSan)
// and must give the same results as running them one after another.
TEST(FuzzHarness, ParallelSeedsAreIndependent) {
    const GeneratorProfile& profile = *find_profile("balanced");
    constexpr std::uint64_t kThreads = 4;
    std::vector<FuzzResult> parallel(kThreads);
    {
        std::vector<std::thread> threads;
        for (std::uint64_t t = 0; t < kThreads; ++t) {
            threads.emplace_back([&, t] {
                parallel[t] = fuzz_compare<matching::ReferenceEngine>(profile, 100 + t, 3000);
            });
        }
        for (auto& th : threads)
            th.join();
    }
    for (std::uint64_t t = 0; t < kThreads; ++t) {
        const FuzzResult serial = fuzz_compare<matching::ReferenceEngine>(profile, 100 + t, 3000);
        EXPECT_TRUE(parallel[t].ok) << parallel[t].failure;
        EXPECT_EQ(parallel[t].events, serial.events);
        EXPECT_EQ(parallel[t].event_counts, serial.event_counts);
    }
}

}  // namespace
}  // namespace bistlab::testing
