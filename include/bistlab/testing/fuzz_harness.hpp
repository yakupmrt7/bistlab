#pragma once

// Differential fuzz harness: feeds one generated command stream to the reference engine (the
// oracle) and to an engine under test, and requires identical complete event logs for every
// command, identical book snapshots (incl. queue order) at regular checkpoints, and a few
// engine-independent properties on the reference (gap-free seq, ts propagation, never crossed,
// capacity respected). Any mismatch is reported with the seed, profile and recent commands so it
// can be replayed.

#include <array>
#include <cstdint>
#include <deque>
#include <sstream>
#include <string>
#include <vector>

#include "bistlab/matching/event_io.hpp"
#include "bistlab/matching/reference_engine.hpp"
#include "bistlab/testing/command_generator.hpp"

namespace bistlab::testing {

struct FuzzResult {
    bool ok = true;
    std::uint64_t commands = 0;
    std::uint64_t events = 0;
    std::array<std::uint64_t, 5> event_counts{};   // indexed by matching::EventType
    std::array<std::uint64_t, 8> reject_counts{};  // indexed by matching::RejectReason
    std::array<std::uint64_t, 8> cancel_counts{};  // indexed by matching::CancelReason
    std::string failure;                           // empty if ok
};

namespace detail {

inline std::string describe_failure(const GeneratorProfile& profile, std::uint64_t seed,
                                    std::uint64_t index, const std::string& what,
                                    const std::deque<matching::Command>& recent,
                                    const std::vector<matching::Event>& expected,
                                    const std::vector<matching::Event>& actual) {
    std::ostringstream os;
    os << "FUZZ MISMATCH profile=" << profile.name << " seed=" << seed << " command_index=" << index
       << " : " << what << "\nrecent commands (oldest first):\n";
    for (const auto& c : recent)
        os << "  " << matching::to_string(c) << '\n';
    os << "expected (reference) events:\n";
    for (const auto& e : expected)
        os << "  " << matching::to_string(e) << '\n';
    os << "actual events:\n";
    for (const auto& e : actual)
        os << "  " << matching::to_string(e) << '\n';
    return os.str();
}

}  // namespace detail

// `Engine` must be constructible from a BookConfig and provide
// `process(const Command&, Sink&&)` and `snapshot()`.
template <class Engine>
FuzzResult fuzz_compare(const GeneratorProfile& profile, std::uint64_t seed, std::uint64_t commands,
                        std::uint64_t snapshot_every = 64) {
    using namespace matching;
    const BookConfig config = fuzz_config(profile);
    ReferenceEngine ref(config);
    Engine under_test(config);
    CommandGenerator gen(profile, config, seed);

    FuzzResult result;
    std::deque<Command> recent;
    std::vector<Event> expected;
    std::vector<Event> actual;
    SeqNo expected_seq = 0;

    const auto fail = [&](std::uint64_t index, const std::string& what) {
        result.ok = false;
        result.failure =
            detail::describe_failure(profile, seed, index, what, recent, expected, actual);
    };

    for (std::uint64_t i = 0; i < commands; ++i) {
        const Command c = gen.next(ref);
        recent.push_back(c);
        if (recent.size() > 12)
            recent.pop_front();

        expected.clear();
        actual.clear();
        ref.process(c, [&](const Event& e) { expected.push_back(e); });
        under_test.process(c, [&](const Event& e) { actual.push_back(e); });
        ++result.commands;

        for (const Event& e : expected) {  // engine-independent properties of the oracle
            if (e.seq != ++expected_seq) {
                fail(i, "reference sequence numbers are not gap-free");
                return result;
            }
            if (e.ts != c.ts) {
                fail(i, "event timestamp differs from its command's timestamp");
                return result;
            }
            ++result.events;
            ++result.event_counts[static_cast<std::size_t>(e.type)];
            if (e.type == EventType::Rejected)
                ++result.reject_counts[static_cast<std::size_t>(e.reject)];
            if (e.type == EventType::Canceled)
                ++result.cancel_counts[static_cast<std::size_t>(e.cancel)];
        }

        if (expected != actual) {
            fail(i, "event logs differ");
            return result;
        }

        if ((i + 1) % snapshot_every == 0 || i + 1 == commands) {
            const BookSnapshot want = ref.snapshot();
            const BookSnapshot got = under_test.snapshot();
            if (want != got) {
                fail(i, "book snapshots differ\nexpected:\n" + to_string(want) + "actual:\n" +
                            to_string(got));
                return result;
            }
            if (!want.bids.empty() && !want.asks.empty() &&
                want.bids.front().price >= want.asks.front().price) {
                fail(i, "book is crossed after a command");
                return result;
            }
            std::size_t resting = 0;
            for (const auto& l : want.bids)
                resting += l.queue.size();
            for (const auto& l : want.asks)
                resting += l.queue.size();
            if (resting > config.max_open_orders) {
                fail(i, "more resting orders than max_open_orders");
                return result;
            }
        }
    }
    return result;
}

}  // namespace bistlab::testing
