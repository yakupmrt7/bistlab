#pragma once

// Reference engine wrapped with one injected bug, used to prove that the fuzz harness has teeth:
// each fault must be detected. Faults trigger only after some warm-up so the stream has state.

#include <cstddef>
#include <cstdint>

#include "bistlab/matching/reference_engine.hpp"

namespace bistlab::testing {

enum class Fault : std::uint8_t {
    TradePriceOffByOneTick,  // event-log divergence: wrong price on the first late Trade
    DropUserCancelEvent,     // event-log divergence: a Canceled event goes missing
    WrongRejectReason,       // event-log divergence: wrong RejectReason
    SequenceSkip,            // event-log divergence: sequence gap
    SnapshotQuantityDrift,   // state-only divergence: events fine, book state subtly wrong
    SnapshotQueueSwap,       // state-only divergence: queue order (time priority) wrong
};

template <Fault F>
class FaultyEngine {
public:
    explicit FaultyEngine(matching::BookConfig config) : inner_(std::move(config)) {}

    template <class Sink>
    void process(const matching::Command& c, Sink&& sink) {
        ++commands_;
        inner_.process(c, [&](const matching::Event& original) {
            matching::Event e = original;
            if (armed())
                mutate(e);
            if (F == Fault::DropUserCancelEvent && dropped_this_event_) {
                dropped_this_event_ = false;
                return;
            }
            sink(static_cast<const matching::Event&>(e));
        });
    }

    [[nodiscard]] matching::BookSnapshot snapshot() const {
        matching::BookSnapshot s = inner_.snapshot();
        if (commands_ < 200)
            return s;
        if (F == Fault::SnapshotQuantityDrift) {
            for (auto& l : s.bids) {
                if (!l.queue.empty()) {
                    l.queue.front().qty += Quantity::from_raw(1);
                    l.total += Quantity::from_raw(1);
                    break;
                }
            }
        }
        if (F == Fault::SnapshotQueueSwap) {
            for (auto& l : s.asks) {
                if (l.queue.size() >= 2) {
                    std::swap(l.queue[0], l.queue[1]);
                    break;
                }
            }
        }
        return s;
    }

private:
    [[nodiscard]] bool armed() const { return commands_ >= 200 && !fired_; }

    void mutate(matching::Event& e) {
        using namespace matching;
        switch (F) {
            case Fault::TradePriceOffByOneTick:
                if (e.type == EventType::Trade) {
                    e.price = e.price + Price::from_raw(100);
                    fired_ = true;
                }
                break;
            case Fault::DropUserCancelEvent:
                if (e.type == EventType::Canceled && e.cancel == CancelReason::UserRequested) {
                    dropped_this_event_ = true;
                    fired_ = true;
                }
                break;
            case Fault::WrongRejectReason:
                if (e.type == EventType::Rejected && e.reject == RejectReason::UnknownOrder) {
                    e.reject = RejectReason::InvalidPrice;
                    fired_ = true;
                }
                break;
            case Fault::SequenceSkip:
                e.seq += 1;
                fired_ = true;
                break;
            case Fault::SnapshotQuantityDrift:
            case Fault::SnapshotQueueSwap:
                break;
        }
    }

    matching::ReferenceEngine inner_;
    std::uint64_t commands_ = 0;
    bool fired_ = false;
    bool dropped_this_event_ = false;
};

}  // namespace bistlab::testing
