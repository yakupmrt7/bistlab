// Scenario tests of the order semantics in docs/design/matching-semantics.md. They are typed over
// the engine implementation so that the reference engine and every fast engine must satisfy
// exactly the same hand-written expectations.

#include <gtest/gtest.h>

#include <vector>

#include "bistlab/matching/fast_engine.hpp"
#include "bistlab/matching/reference_engine.hpp"
#include "engine_test_util.hpp"

namespace bistlab::matching {
namespace {

using namespace testing;  // NOLINT(google-build-using-namespace)

constexpr ParticipantId kA = 1;
constexpr ParticipantId kB = 2;
constexpr ParticipantId kC = 3;

template <class E>
class EngineScenarios : public ::testing::Test {
protected:
    explicit EngineScenarios(std::uint32_t cap = 16) : engine(test_config(cap)) {}

    // Runs one command; returns its events with seq/ts stripped. Checks the seq/ts contract.
    std::vector<Event> run(Command c) {
        c.ts = Timestamp::from_unix_ns(++clock_);
        std::vector<Event> events;
        engine.process(c, VectorSink{&events});
        for (const Event& e : events) {
            EXPECT_EQ(e.seq, ++last_seq_) << "sequence numbers must be gap-free";
            EXPECT_EQ(e.ts, c.ts) << "events carry the timestamp of their command";
        }
        return stripped(std::move(events));
    }

    static Command limit(OrderId id, ParticipantId p, Side s, const char* px, std::uint64_t q) {
        return Command::new_order({}, id, p, s, OrderType::Limit, P(px), Q(q));
    }
    static Command market(OrderId id, ParticipantId p, Side s, std::uint64_t q) {
        return Command::new_order({}, id, p, s, OrderType::Market, Price{}, Q(q));
    }
    static Command ioc(OrderId id, ParticipantId p, Side s, const char* px, std::uint64_t q) {
        return Command::new_order({}, id, p, s, OrderType::Ioc, P(px), Q(q));
    }
    static Command fok(OrderId id, ParticipantId p, Side s, const char* px, std::uint64_t q) {
        return Command::new_order({}, id, p, s, OrderType::Fok, P(px), Q(q));
    }
    static Command cancel(OrderId id) { return Command::cancel({}, id); }
    static Command replace(OrderId id, const char* px, std::uint64_t q) {
        return Command::replace({}, id, P(px), Q(q));
    }

    // Expected-event builders (ts/seq are stripped, so they are zero here).
    static Event accepted(OrderId id, Side s, OrderType t, const char* px, std::uint64_t q) {
        return Event::accepted({}, id, s, t, t == OrderType::Market ? Price{} : P(px), Q(q));
    }
    static Event rejected(OrderId id, RejectReason r) { return Event::rejected({}, id, r); }
    static Event trade(OrderId aggr, OrderId passive, Side aggr_side, const char* px,
                       std::uint64_t q) {
        return Event::trade({}, aggr, passive, aggr_side, P(px), Q(q));
    }
    static Event canceled(OrderId id, Side s, const char* px, std::uint64_t q, CancelReason r) {
        return Event::canceled({}, id, s, px ? P(px) : Price{}, Q(q), r);
    }
    static Event replaced(OrderId id, Side s, const char* old_px, std::uint64_t old_q,
                          const char* new_px, std::uint64_t new_q) {
        return Event::replaced({}, id, s, P(old_px), Q(old_q), P(new_px), Q(new_q));
    }

    // (id, qty) of the queue at a price, or empty if no such level.
    std::vector<std::pair<OrderId, std::uint64_t>> queue_at(Side side, const char* px) {
        const BookSnapshot snap = engine.snapshot();
        for (const LevelInfo& l : (side == Side::Buy ? snap.bids : snap.asks)) {
            if (l.price == P(px)) {
                std::vector<std::pair<OrderId, std::uint64_t>> out;
                out.reserve(l.queue.size());
                for (const QueueEntry& q : l.queue)
                    out.emplace_back(q.id, q.qty.raw());
                return out;
            }
        }
        return {};
    }
    std::size_t resting_orders() {
        const BookSnapshot snap = engine.snapshot();
        std::size_t n = 0;
        for (const LevelInfo& l : snap.bids)
            n += l.queue.size();
        for (const LevelInfo& l : snap.asks)
            n += l.queue.size();
        return n;
    }

    E engine;
    std::int64_t clock_ = 1000;
    SeqNo last_seq_ = 0;
};

using Pairs = std::vector<std::pair<OrderId, std::uint64_t>>;
using Events = std::vector<Event>;

using EngineTypes = ::testing::Types<ReferenceEngine, SortedVectorEngine, LadderEngine>;
TYPED_TEST_SUITE(EngineScenarios, EngineTypes);

// --- §2 validation ---------------------------------------------------------------------------

TYPED_TEST(EngineScenarios, RejectsInvalidOrders) {
    using T = TestFixture;
    EXPECT_EQ(this->run(T::limit(0, kA, Side::Buy, "10.00", 5)),
              Events{T::rejected(0, RejectReason::InvalidOrderId)});
    EXPECT_EQ(this->run(T::limit(1, kA, Side::Buy, "10.00", 0)),
              Events{T::rejected(1, RejectReason::InvalidQuantity)});
    EXPECT_EQ(this->run(T::limit(2, kA, Side::Buy, "10.01", 5)),  // 0.05 tick above 10.00
              Events{T::rejected(2, RejectReason::InvalidPrice)});
    EXPECT_EQ(this->run(T::limit(3, kA, Side::Buy, "0.99", 5)),  // below min_price
              Events{T::rejected(3, RejectReason::InvalidPrice)});
    EXPECT_EQ(this->run(T::limit(4, kA, Side::Buy, "100.25", 5)),  // above max_price
              Events{T::rejected(4, RejectReason::InvalidPrice)});
    EXPECT_EQ(this->run(T::ioc(5, kA, Side::Buy, "10.01", 5)),
              Events{T::rejected(5, RejectReason::InvalidPrice)});
    EXPECT_EQ(this->run(T::fok(6, kA, Side::Buy, "10.01", 5)),
              Events{T::rejected(6, RejectReason::InvalidPrice)});
    EXPECT_EQ(this->resting_orders(), 0U);
}

TYPED_TEST(EngineScenarios, ValidationOrderIsIdThenQuantityThenPrice) {
    using T = TestFixture;
    // Everything wrong at once: id 0 wins over quantity, quantity over price.
    EXPECT_EQ(this->run(T::limit(0, kA, Side::Buy, "10.01", 0)),
              Events{T::rejected(0, RejectReason::InvalidOrderId)});
    EXPECT_EQ(this->run(T::limit(1, kA, Side::Buy, "10.01", 0)),
              Events{T::rejected(1, RejectReason::InvalidQuantity)});
}

TYPED_TEST(EngineScenarios, MarketOrderPriceFieldIsIgnored) {
    using T = TestFixture;
    Command c = T::market(1, kA, Side::Buy, 5);
    c.price = Price::from_raw(7);  // garbage, off-lattice
    EXPECT_EQ(this->run(c),
              (Events{T::accepted(1, Side::Buy, OrderType::Market, nullptr, 5),
                      T::canceled(1, Side::Buy, nullptr, 5, CancelReason::Unfilled)}));
}

TYPED_TEST(EngineScenarios, DuplicateIdOnlyRejectedWhileResting) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    EXPECT_EQ(this->run(T::limit(1, kB, Side::Sell, "20.00", 5)),
              Events{T::rejected(1, RejectReason::DuplicateOrderId)});
    // After the order is gone the id is free again.
    this->run(T::cancel(1));
    EXPECT_EQ(this->run(T::limit(1, kB, Side::Sell, "20.00", 5)),
              Events{T::accepted(1, Side::Sell, OrderType::Limit, "20.00", 5)});
}

TYPED_TEST(EngineScenarios, DuplicateCheckPrecedesCapacityCheck) {
    using T = TestFixture;
    for (OrderId id = 1; id <= 16; ++id)
        this->run(T::limit(id, kA, Side::Buy, "10.00", 1));
    EXPECT_EQ(this->run(T::limit(3, kA, Side::Buy, "10.00", 1)),
              Events{T::rejected(3, RejectReason::DuplicateOrderId)});
}

// --- §3 limit orders and §5 matching ---------------------------------------------------------

TYPED_TEST(EngineScenarios, LimitOrderRestsWhenNotCrossing) {
    using T = TestFixture;
    EXPECT_EQ(this->run(T::limit(1, kA, Side::Buy, "10.00", 5)),
              Events{T::accepted(1, Side::Buy, OrderType::Limit, "10.00", 5)});
    EXPECT_EQ(this->run(T::limit(2, kB, Side::Sell, "10.05", 7)),
              Events{T::accepted(2, Side::Sell, OrderType::Limit, "10.05", 7)});
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), (Pairs{{1, 5}}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.05"), (Pairs{{2, 7}}));
}

TYPED_TEST(EngineScenarios, CrossingLimitTradesAtRestingPriceAndFullyFills) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 5));
    // Buyer willing to pay 10.50 trades at the resting 10.00 (price improvement).
    EXPECT_EQ(this->run(T::limit(2, kB, Side::Buy, "10.50", 5)),
              (Events{T::accepted(2, Side::Buy, OrderType::Limit, "10.50", 5),
                      T::trade(2, 1, Side::Buy, "10.00", 5)}));
    EXPECT_EQ(this->resting_orders(), 0U);
}

TYPED_TEST(EngineScenarios, PartialFillOfAggressorRestsRemainder) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 3));
    EXPECT_EQ(this->run(T::limit(2, kB, Side::Buy, "10.00", 8)),
              (Events{T::accepted(2, Side::Buy, OrderType::Limit, "10.00", 8),
                      T::trade(2, 1, Side::Buy, "10.00", 3)}));
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), (Pairs{{2, 5}}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), Pairs{});
}

TYPED_TEST(EngineScenarios, PartialFillOfPassiveKeepsItsQueuePosition) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 10));
    this->run(T::limit(2, kB, Side::Sell, "10.00", 10));
    EXPECT_EQ(this->run(T::limit(3, kC, Side::Buy, "10.00", 4)),
              (Events{T::accepted(3, Side::Buy, OrderType::Limit, "10.00", 4),
                      T::trade(3, 1, Side::Buy, "10.00", 4)}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{1, 6}, {2, 10}}));
}

TYPED_TEST(EngineScenarios, TimePriorityWithinLevelIsFifo) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 2));
    this->run(T::limit(2, kB, Side::Sell, "10.00", 2));
    this->run(T::limit(3, kA, Side::Sell, "10.00", 2));
    EXPECT_EQ(this->run(T::limit(9, kC, Side::Buy, "10.00", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Limit, "10.00", 5),
                      T::trade(9, 1, Side::Buy, "10.00", 2), T::trade(9, 2, Side::Buy, "10.00", 2),
                      T::trade(9, 3, Side::Buy, "10.00", 1)}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{3, 1}}));
}

TYPED_TEST(EngineScenarios, PricePriorityAcrossLevelsBuyAggressor) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.10", 2));
    this->run(T::limit(2, kA, Side::Sell, "10.00", 2));  // better (lower) ask, arrives later
    this->run(T::limit(3, kA, Side::Sell, "10.05", 2));
    EXPECT_EQ(this->run(T::limit(9, kB, Side::Buy, "10.10", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Limit, "10.10", 5),
                      T::trade(9, 2, Side::Buy, "10.00", 2), T::trade(9, 3, Side::Buy, "10.05", 2),
                      T::trade(9, 1, Side::Buy, "10.10", 1)}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.10"), (Pairs{{1, 1}}));
}

TYPED_TEST(EngineScenarios, PricePriorityAcrossLevelsSellAggressor) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "9.90", 2));
    this->run(T::limit(2, kA, Side::Buy, "10.00", 2));  // better (higher) bid
    this->run(T::limit(3, kA, Side::Buy, "9.95", 2));
    EXPECT_EQ(this->run(T::limit(9, kB, Side::Sell, "9.90", 5)),
              (Events{T::accepted(9, Side::Sell, OrderType::Limit, "9.90", 5),
                      T::trade(9, 2, Side::Sell, "10.00", 2), T::trade(9, 3, Side::Sell, "9.95", 2),
                      T::trade(9, 1, Side::Sell, "9.90", 1)}));
}

TYPED_TEST(EngineScenarios, LimitDoesNotSweepBeyondItsPrice) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 2));
    this->run(T::limit(2, kA, Side::Sell, "10.05", 2));
    EXPECT_EQ(this->run(T::limit(9, kB, Side::Buy, "10.00", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Limit, "10.00", 5),
                      T::trade(9, 1, Side::Buy, "10.00", 2)}));
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), (Pairs{{9, 3}}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.05"), (Pairs{{2, 2}}));
}

TYPED_TEST(EngineScenarios, TradesAcrossTickBandBoundary) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "9.99", 1));   // 0.01 band
    this->run(T::limit(2, kA, Side::Sell, "10.00", 1));  // first price of 0.05 band
    this->run(T::limit(3, kA, Side::Sell, "10.05", 1));
    EXPECT_EQ(this->run(T::limit(9, kB, Side::Buy, "10.05", 3)),
              (Events{T::accepted(9, Side::Buy, OrderType::Limit, "10.05", 3),
                      T::trade(9, 1, Side::Buy, "9.99", 1), T::trade(9, 2, Side::Buy, "10.00", 1),
                      T::trade(9, 3, Side::Buy, "10.05", 1)}));
}

// --- market orders ---------------------------------------------------------------------------

TYPED_TEST(EngineScenarios, MarketOrderSweepsMultipleLevels) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 2));
    this->run(T::limit(2, kA, Side::Sell, "50.00", 2));
    EXPECT_EQ(
        this->run(T::market(9, kB, Side::Buy, 4)),
        (Events{T::accepted(9, Side::Buy, OrderType::Market, nullptr, 4),
                T::trade(9, 1, Side::Buy, "10.00", 2), T::trade(9, 2, Side::Buy, "50.00", 2)}));
    EXPECT_EQ(this->resting_orders(), 0U);
}

TYPED_TEST(EngineScenarios, MarketOrderRemainderIsCanceledNotRested) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 3));
    EXPECT_EQ(this->run(T::market(9, kB, Side::Sell, 5)),
              (Events{T::accepted(9, Side::Sell, OrderType::Market, nullptr, 5),
                      T::trade(9, 1, Side::Sell, "10.00", 3),
                      T::canceled(9, Side::Sell, nullptr, 2, CancelReason::Unfilled)}));
    EXPECT_EQ(this->resting_orders(), 0U);
}

TYPED_TEST(EngineScenarios, MarketOrderAgainstEmptyBook) {
    using T = TestFixture;
    EXPECT_EQ(this->run(T::market(9, kB, Side::Buy, 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Market, nullptr, 5),
                      T::canceled(9, Side::Buy, nullptr, 5, CancelReason::Unfilled)}));
}

// --- IOC -------------------------------------------------------------------------------------

TYPED_TEST(EngineScenarios, IocFillsWhatItCanAndCancelsRemainder) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 3));
    EXPECT_EQ(this->run(T::ioc(9, kB, Side::Buy, "10.00", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Ioc, "10.00", 5),
                      T::trade(9, 1, Side::Buy, "10.00", 3),
                      T::canceled(9, Side::Buy, "10.00", 2, CancelReason::Unfilled)}));
    EXPECT_EQ(this->resting_orders(), 0U);
}

TYPED_TEST(EngineScenarios, IocThatDoesNotCrossIsCanceledInFull) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.05", 3));
    EXPECT_EQ(this->run(T::ioc(9, kB, Side::Buy, "10.00", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Ioc, "10.00", 5),
                      T::canceled(9, Side::Buy, "10.00", 5, CancelReason::Unfilled)}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.05"), (Pairs{{1, 3}}));
}

TYPED_TEST(EngineScenarios, FullyFilledIocHasNoCancelEvent) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 5));
    EXPECT_EQ(this->run(T::ioc(9, kB, Side::Buy, "10.00", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Ioc, "10.00", 5),
                      T::trade(9, 1, Side::Buy, "10.00", 5)}));
}

// --- FOK -------------------------------------------------------------------------------------

TYPED_TEST(EngineScenarios, FokFillsAcrossLevelsWhenFullyAvailable) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 2));
    this->run(T::limit(2, kA, Side::Sell, "10.05", 3));
    EXPECT_EQ(
        this->run(T::fok(9, kB, Side::Buy, "10.05", 5)),
        (Events{T::accepted(9, Side::Buy, OrderType::Fok, "10.05", 5),
                T::trade(9, 1, Side::Buy, "10.00", 2), T::trade(9, 2, Side::Buy, "10.05", 3)}));
    EXPECT_EQ(this->resting_orders(), 0U);
}

TYPED_TEST(EngineScenarios, FokKilledWhenNotEnoughLiquidityAndBookUntouched) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 2));
    this->run(T::limit(2, kA, Side::Sell, "10.05", 2));
    const BookSnapshot before = this->engine.snapshot();
    EXPECT_EQ(this->run(T::fok(9, kB, Side::Buy, "10.05", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Fok, "10.05", 5),
                      T::canceled(9, Side::Buy, "10.05", 5, CancelReason::FokUnfillable)}));
    EXPECT_EQ(this->engine.snapshot(), before);
}

TYPED_TEST(EngineScenarios, FokDoesNotCountLiquidityBeyondItsLimit) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 2));
    this->run(T::limit(2, kA, Side::Sell, "10.10", 10));  // plenty, but beyond the limit
    EXPECT_EQ(this->run(T::fok(9, kB, Side::Buy, "10.05", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Fok, "10.05", 5),
                      T::canceled(9, Side::Buy, "10.05", 5, CancelReason::FokUnfillable)}));
}

TYPED_TEST(EngineScenarios, FokExactQuantityIsFillable) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    EXPECT_EQ(this->run(T::fok(9, kB, Side::Sell, "10.00", 5)),
              (Events{T::accepted(9, Side::Sell, OrderType::Fok, "10.00", 5),
                      T::trade(9, 1, Side::Sell, "10.00", 5)}));
}

TYPED_TEST(EngineScenarios, FokKilledIfOwnOrderIsAheadOfSufficientLiquidity) {
    using T = TestFixture;
    this->run(T::limit(1, kB, Side::Sell, "10.00", 2));
    this->run(T::limit(2, kA, Side::Sell, "10.00", 2));  // same participant as the FOK taker
    this->run(T::limit(3, kB, Side::Sell, "10.00", 10));
    EXPECT_EQ(this->run(T::fok(9, kA, Side::Buy, "10.00", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Fok, "10.00", 5),
                      T::canceled(9, Side::Buy, "10.00", 5, CancelReason::FokUnfillable)}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{1, 2}, {2, 2}, {3, 10}}));
}

TYPED_TEST(EngineScenarios, FokFilledIfOwnOrderIsBehindSufficientLiquidity) {
    using T = TestFixture;
    this->run(T::limit(1, kB, Side::Sell, "10.00", 5));
    this->run(T::limit(2, kA, Side::Sell, "10.00", 5));  // behind; never reached
    EXPECT_EQ(this->run(T::fok(9, kA, Side::Buy, "10.00", 5)),
              (Events{T::accepted(9, Side::Buy, OrderType::Fok, "10.00", 5),
                      T::trade(9, 1, Side::Buy, "10.00", 5)}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{2, 5}}));
}

// --- §6 self-trade prevention ----------------------------------------------------------------

TYPED_TEST(EngineScenarios, SelfTradeCancelsAggressorAndKeepsPassive) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 5));
    EXPECT_EQ(this->run(T::limit(2, kA, Side::Buy, "10.00", 3)),
              (Events{T::accepted(2, Side::Buy, OrderType::Limit, "10.00", 3),
                      T::canceled(2, Side::Buy, "10.00", 3, CancelReason::SelfTradePrevented)}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{1, 5}}));
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), Pairs{});  // the Limit aggressor did not rest
}

TYPED_TEST(EngineScenarios, TradesBeforeSelfTradeStand) {
    using T = TestFixture;
    this->run(T::limit(1, kB, Side::Sell, "10.00", 2));
    this->run(T::limit(2, kA, Side::Sell, "10.00", 2));  // own, second in queue
    this->run(T::limit(3, kC, Side::Sell, "10.05", 2));
    EXPECT_EQ(this->run(T::limit(9, kA, Side::Buy, "10.05", 6)),
              (Events{T::accepted(9, Side::Buy, OrderType::Limit, "10.05", 6),
                      T::trade(9, 1, Side::Buy, "10.00", 2),
                      T::canceled(9, Side::Buy, "10.05", 4, CancelReason::SelfTradePrevented)}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{2, 2}}));
    EXPECT_EQ(this->queue_at(Side::Sell, "10.05"), (Pairs{{3, 2}}));  // not reached
}

TYPED_TEST(EngineScenarios, SelfTradeAppliesToMarketAndIoc) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 5));
    EXPECT_EQ(this->run(T::market(2, kA, Side::Buy, 3)),
              (Events{T::accepted(2, Side::Buy, OrderType::Market, nullptr, 3),
                      T::canceled(2, Side::Buy, nullptr, 3, CancelReason::SelfTradePrevented)}));
    EXPECT_EQ(this->run(T::ioc(3, kA, Side::Buy, "10.00", 3)),
              (Events{T::accepted(3, Side::Buy, OrderType::Ioc, "10.00", 3),
                      T::canceled(3, Side::Buy, "10.00", 3, CancelReason::SelfTradePrevented)}));
}

TYPED_TEST(EngineScenarios, SameParticipantOnSameSideDoesNotInteract) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    EXPECT_EQ(this->run(T::limit(2, kA, Side::Buy, "10.00", 5)),
              Events{T::accepted(2, Side::Buy, OrderType::Limit, "10.00", 5)});
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), (Pairs{{1, 5}, {2, 5}}));
}

// --- §10 cancel ------------------------------------------------------------------------------

TYPED_TEST(EngineScenarios, CancelRemovesRestingOrder) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    this->run(T::limit(2, kA, Side::Buy, "10.00", 7));
    EXPECT_EQ(this->run(T::cancel(1)),
              Events{T::canceled(1, Side::Buy, "10.00", 5, CancelReason::UserRequested)});
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), (Pairs{{2, 7}}));
}

TYPED_TEST(EngineScenarios, CancelReportsOpenQuantityAfterPartialFill) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 10));
    this->run(T::limit(2, kB, Side::Sell, "10.00", 4));
    EXPECT_EQ(this->run(T::cancel(1)),
              Events{T::canceled(1, Side::Buy, "10.00", 6, CancelReason::UserRequested)});
}

TYPED_TEST(EngineScenarios, CancelOfLastOrderClearsTheLevel) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    this->run(T::cancel(1));
    EXPECT_TRUE(this->engine.snapshot().bids.empty());
}

TYPED_TEST(EngineScenarios, CancelUnknownAfterFillAndTwiceIsRejected) {
    using T = TestFixture;
    EXPECT_EQ(this->run(T::cancel(42)), Events{T::rejected(42, RejectReason::UnknownOrder)});
    this->run(T::limit(1, kA, Side::Sell, "10.00", 5));
    this->run(T::limit(2, kB, Side::Buy, "10.00", 5));  // fully fills order 1
    EXPECT_EQ(this->run(T::cancel(1)), Events{T::rejected(1, RejectReason::UnknownOrder)});
    this->run(T::limit(3, kA, Side::Buy, "10.00", 5));
    this->run(T::cancel(3));
    EXPECT_EQ(this->run(T::cancel(3)), Events{T::rejected(3, RejectReason::UnknownOrder)});
}

TYPED_TEST(EngineScenarios, CannotCancelNonRestingOrderTypes) {
    using T = TestFixture;
    this->run(T::ioc(1, kA, Side::Buy, "10.00", 5));  // canceled immediately, never rested
    EXPECT_EQ(this->run(T::cancel(1)), Events{T::rejected(1, RejectReason::UnknownOrder)});
}

// --- §11 replace -----------------------------------------------------------------------------

TYPED_TEST(EngineScenarios, ReplaceQuantityDownKeepsPriority) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 10));
    this->run(T::limit(2, kB, Side::Sell, "10.00", 10));
    EXPECT_EQ(this->run(T::replace(1, "10.00", 4)),
              Events{T::replaced(1, Side::Sell, "10.00", 10, "10.00", 4)});
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{1, 4}, {2, 10}}));
    // Order 1 still trades first.
    EXPECT_EQ(this->run(T::limit(9, kC, Side::Buy, "10.00", 1)),
              (Events{T::accepted(9, Side::Buy, OrderType::Limit, "10.00", 1),
                      T::trade(9, 1, Side::Buy, "10.00", 1)}));
}

TYPED_TEST(EngineScenarios, ReplaceNoOpKeepsPriority) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 10));
    this->run(T::limit(2, kB, Side::Sell, "10.00", 10));
    EXPECT_EQ(this->run(T::replace(1, "10.00", 10)),
              Events{T::replaced(1, Side::Sell, "10.00", 10, "10.00", 10)});
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{1, 10}, {2, 10}}));
}

TYPED_TEST(EngineScenarios, ReplaceQuantityUpLosesPriority) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.00", 10));
    this->run(T::limit(2, kB, Side::Sell, "10.00", 10));
    EXPECT_EQ(this->run(T::replace(1, "10.00", 11)),
              Events{T::replaced(1, Side::Sell, "10.00", 10, "10.00", 11)});
    EXPECT_EQ(this->queue_at(Side::Sell, "10.00"), (Pairs{{2, 10}, {1, 11}}));
}

TYPED_TEST(EngineScenarios, ReplacePriceChangeLosesPriorityAndMovesLevel) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    this->run(T::limit(2, kB, Side::Buy, "10.05", 5));
    this->run(T::limit(3, kC, Side::Buy, "10.05", 5));
    EXPECT_EQ(this->run(T::replace(1, "10.05", 5)),
              Events{T::replaced(1, Side::Buy, "10.00", 5, "10.05", 5)});
    EXPECT_EQ(this->queue_at(Side::Buy, "10.05"), (Pairs{{2, 5}, {3, 5}, {1, 5}}));
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), Pairs{});
}

TYPED_TEST(EngineScenarios, ReplaceQuantityDownWithPriceChangeStillLosesPriority) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    this->run(T::limit(2, kB, Side::Buy, "10.05", 5));
    this->run(T::replace(1, "10.05", 2));
    EXPECT_EQ(this->queue_at(Side::Buy, "10.05"), (Pairs{{2, 5}, {1, 2}}));
}

TYPED_TEST(EngineScenarios, ReplaceToCrossingPriceTradesThenRestsRemainder) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.10", 3));
    this->run(T::limit(2, kB, Side::Buy, "10.00", 5));
    EXPECT_EQ(this->run(T::replace(2, "10.10", 5)),
              (Events{T::replaced(2, Side::Buy, "10.00", 5, "10.10", 5),
                      T::trade(2, 1, Side::Buy, "10.10", 3)}));
    EXPECT_EQ(this->queue_at(Side::Buy, "10.10"), (Pairs{{2, 2}}));
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), Pairs{});
}

TYPED_TEST(EngineScenarios, ReplaceThatTradesCompletelyRemovesTheOrder) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.10", 5));
    this->run(T::limit(2, kB, Side::Buy, "10.00", 5));
    this->run(T::replace(2, "10.10", 5));
    EXPECT_EQ(this->resting_orders(), 0U);
    EXPECT_EQ(this->run(T::cancel(2)), Events{T::rejected(2, RejectReason::UnknownOrder)});
}

TYPED_TEST(EngineScenarios, ReplaceIntoSelfTradeIsPreventedAfterReplacedEvent) {
    using T = TestFixture;
    this->run(T::limit(1, kA, Side::Sell, "10.10", 3));
    this->run(T::limit(2, kA, Side::Buy, "10.00", 5));
    EXPECT_EQ(this->run(T::replace(2, "10.10", 5)),
              (Events{T::replaced(2, Side::Buy, "10.00", 5, "10.10", 5),
                      T::canceled(2, Side::Buy, "10.10", 5, CancelReason::SelfTradePrevented)}));
    EXPECT_EQ(this->resting_orders(), 1U);  // only the passive sell remains
}

TYPED_TEST(EngineScenarios, ReplaceRejects) {
    using T = TestFixture;
    EXPECT_EQ(this->run(T::replace(7, "10.00", 5)),
              Events{T::rejected(7, RejectReason::UnknownOrder)});
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    EXPECT_EQ(this->run(T::replace(1, "10.00", 0)),
              Events{T::rejected(1, RejectReason::InvalidQuantity)});
    EXPECT_EQ(this->run(T::replace(1, "10.01", 5)),
              Events{T::rejected(1, RejectReason::InvalidPrice)});
    EXPECT_EQ(this->run(T::replace(1, "100.25", 5)),
              Events{T::rejected(1, RejectReason::InvalidPrice)});
    EXPECT_EQ(this->queue_at(Side::Buy, "10.00"), (Pairs{{1, 5}}));  // untouched
}

TYPED_TEST(EngineScenarios, ReplaceValidationOrderIsUnknownThenQuantityThenPrice) {
    using T = TestFixture;
    EXPECT_EQ(this->run(T::replace(7, "10.01", 0)),
              Events{T::rejected(7, RejectReason::UnknownOrder)});
    this->run(T::limit(1, kA, Side::Buy, "10.00", 5));
    EXPECT_EQ(this->run(T::replace(1, "10.01", 0)),
              Events{T::rejected(1, RejectReason::InvalidQuantity)});
}

// --- §9 capacity -----------------------------------------------------------------------------

TYPED_TEST(EngineScenarios, CapacityRejectsEvenIfOrderWouldTradeCompletely) {
    using T = TestFixture;
    for (OrderId id = 1; id <= 16; ++id)
        this->run(T::limit(id, kA, Side::Sell, "10.00", 1));
    EXPECT_EQ(this->resting_orders(), 16U);
    EXPECT_EQ(this->run(T::limit(100, kB, Side::Buy, "10.00", 1)),
              Events{T::rejected(100, RejectReason::CapacityExceeded)});
    EXPECT_EQ(this->run(T::market(101, kB, Side::Buy, 1)),
              Events{T::rejected(101, RejectReason::CapacityExceeded)});
    EXPECT_EQ(this->resting_orders(), 16U);
}

TYPED_TEST(EngineScenarios, CapacityFreedByCancelAndFill) {
    using T = TestFixture;
    for (OrderId id = 1; id <= 16; ++id)
        this->run(T::limit(id, kA, Side::Sell, "10.00", 1));
    this->run(T::cancel(1));
    EXPECT_EQ(this->run(T::limit(100, kB, Side::Buy, "10.00", 1)),  // fills order 2, needs no slot
              (Events{T::accepted(100, Side::Buy, OrderType::Limit, "10.00", 1),
                      T::trade(100, 2, Side::Buy, "10.00", 1)}));
    EXPECT_EQ(this->resting_orders(), 14U);
}

TYPED_TEST(EngineScenarios, ReplaceNeverNeedsAFreshSlot) {
    using T = TestFixture;
    for (OrderId id = 1; id <= 16; ++id)
        this->run(T::limit(id, kA, Side::Buy, "10.00", 1));
    EXPECT_EQ(this->run(T::replace(5, "10.05", 3)),
              Events{T::replaced(5, Side::Buy, "10.00", 1, "10.05", 3)});
    EXPECT_EQ(this->resting_orders(), 16U);
}

// --- §7 sequence numbers ---------------------------------------------------------------------

TYPED_TEST(EngineScenarios, SequenceNumbersCoverRejectsAndAreGapFree) {
    using T = TestFixture;
    // run() asserts seq == previous + 1 for every event, including rejected commands.
    this->run(T::cancel(1));                             // Rejected #1
    this->run(T::limit(1, kA, Side::Sell, "10.00", 2));  // Accepted #2
    this->run(T::limit(2, kB, Side::Buy, "10.00", 5));   // Accepted #3, Trade #4
    this->run(T::limit(3, kB, Side::Buy, "10.01", 5));   // Rejected #5
    EXPECT_EQ(this->last_seq_, 5U);
    EXPECT_EQ(this->engine.last_seq(), 5U);
}

}  // namespace
}  // namespace bistlab::matching
