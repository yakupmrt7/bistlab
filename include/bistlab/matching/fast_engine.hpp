#pragma once

// The fast matching engine. Semantics are exactly docs/design/matching-semantics.md (cited as
// [SEM §x]); it must produce the same event log and book state as ReferenceEngine, which the fuzz
// harness verifies. The engine is a template over the *level store* (how price levels are
// organised): SortedVectorLevels or LadderLevels, compared in docs/design/orderbook.md.
//
// Hot-path rules: after construction nothing here allocates. Orders live in a fixed OrderPool,
// ids in a fixed IdMap, levels in a store that reserved its capacity up front. Events go to a
// caller-supplied sink, which is responsible for its own allocation behaviour.

#include <cstddef>
#include <cstdint>
#include <utility>

#include "bistlab/book/id_map.hpp"
#include "bistlab/book/level.hpp"
#include "bistlab/book/level_store_ladder.hpp"
#include "bistlab/book/level_store_vector.hpp"
#include "bistlab/book/order_pool.hpp"
#include "bistlab/matching/types.hpp"

namespace bistlab::matching {

template <class Store>
class FastEngine {
public:
    static constexpr const char* kName = Store::kName;

    explicit FastEngine(BookConfig config)
        : config_(std::move(config)),
          pool_(config_.max_open_orders),
          ids_(config_.max_open_orders),
          bids_(config_, true),
          asks_(config_, false) {}

    // Applies one command; every resulting event is passed to `sink(const Event&)` in order.
    template <class Sink>
    void process(const Command& c, Sink&& sink) {
        switch (c.type) {
            case CommandType::New:
                on_new(c, sink);
                break;
            case CommandType::Cancel:
                on_cancel(c, sink);
                break;
            case CommandType::Replace:
                on_replace(c, sink);
                break;
        }
    }

    // Back to the empty state (including the sequence counter) without allocating.
    void clear() {
        pool_.clear();
        ids_.clear();
        bids_.clear();
        asks_.clear();
        seq_ = 0;
    }

    [[nodiscard]] const BookConfig& config() const { return config_; }
    [[nodiscard]] SeqNo last_seq() const { return seq_; }
    [[nodiscard]] std::uint32_t resting_count() const { return pool_.size(); }

    // Allocates; not for the hot path.
    [[nodiscard]] BookSnapshot snapshot() const {
        BookSnapshot snap;
        collect(bids_, snap.bids);
        collect(asks_, snap.asks);
        return snap;
    }

private:
    using Level = book::Level;
    static constexpr std::uint32_t kNil = book::kNil;

    template <class Sink>
    void emit(Sink& sink, Event e) {
        e.seq = ++seq_;
        sink(static_cast<const Event&>(e));
    }

    Store& store(Side s) { return s == Side::Buy ? bids_ : asks_; }

    static bool acceptable(Side incoming_side, Price limit, Price resting) {
        return incoming_side == Side::Buy ? resting <= limit : resting >= limit;
    }

    // Level FIFO maintenance: pool nodes are linked prev/next inside their level.
    void push_back(Level& level, std::uint32_t idx) {
        book::OrderNode& n = pool_[idx];
        n.prev = level.tail;
        n.next = kNil;
        if (level.tail != kNil) {
            pool_[level.tail].next = idx;
        } else {
            level.head = idx;
        }
        level.tail = idx;
        ++level.count;
        level.total += n.qty;
    }

    // Unlinks `idx` from `level` (whose total must already exclude the node's remaining qty or be
    // adjusted by the caller). Does not free the node or erase an emptied level.
    void unlink(Level& level, std::uint32_t idx) {
        const book::OrderNode& n = pool_[idx];
        if (n.prev != kNil) {
            pool_[n.prev].next = n.next;
        } else {
            level.head = n.next;
        }
        if (n.next != kNil) {
            pool_[n.next].prev = n.prev;
        } else {
            level.tail = n.prev;
        }
        --level.count;
    }

    // [SEM §5.3] fillable iff the whole quantity is available at acceptable prices ahead of any
    // resting order of the same participant.
    [[nodiscard]] bool fok_fillable(Side side, ParticipantId participant, Price limit,
                                    Quantity qty) const {
        const Store& opp = side == Side::Buy ? asks_ : bids_;
        Quantity available;
        bool result = false;
        opp.for_each_level([&](const Level& level) {
            if (!acceptable(side, limit, level.price))
                return false;
            for (std::uint32_t i = level.head; i != kNil; i = pool_[i].next) {
                const book::OrderNode& r = pool_[i];
                if (r.participant == participant)
                    return false;
                available += r.qty;
                if (available >= qty) {
                    result = true;
                    return false;
                }
            }
            return true;
        });
        return result;
    }

    // [SEM §5] Match, then rest or cancel the remainder. `px` is zero for Market.
    template <class Sink>
    void match_and_rest(Sink& sink, Timestamp ts, OrderId id, ParticipantId participant, Side side,
                        OrderType type, Price px, Quantity qty) {
        const bool bounded = type != OrderType::Market;

        if (type == OrderType::Fok && !fok_fillable(side, participant, px, qty)) {
            emit(sink, Event::canceled(ts, id, side, px, qty, CancelReason::FokUnfillable));
            return;
        }

        Store& opp = store(opposite(side));
        Quantity remaining = qty;
        bool stopped = false;  // self-trade prevention fired
        while (!remaining.is_zero() && !stopped) {
            Level* level = opp.best();
            if (level == nullptr)
                break;
            if (bounded && !acceptable(side, px, level->price))
                break;

            while (!remaining.is_zero()) {
                const std::uint32_t idx = level->head;
                book::OrderNode& r = pool_[idx];
                if (r.participant == participant) {  // [SEM §6] cancel-newest
                    emit(sink, Event::canceled(ts, id, side, px, remaining,
                                               CancelReason::SelfTradePrevented));
                    remaining = Quantity{};
                    stopped = true;
                    break;
                }
                const Quantity traded = Quantity::min(remaining, r.qty);
                emit(sink, Event::trade(ts, id, r.id, side, r.price, traded));
                r.qty -= traded;
                level->total -= traded;
                remaining -= traded;
                if (r.qty.is_zero()) {
                    unlink(*level, idx);
                    ids_.erase(r.id);
                    pool_.release(idx);
                    if (level->count == 0)
                        break;
                }
            }
            if (level->count == 0)
                opp.erase_best();  // the best level was fully consumed
        }

        if (remaining.is_zero())
            return;

        if (type == OrderType::Limit) {  // [SEM §3] rests at the back of its level
            const std::uint32_t idx = pool_.allocate();
            book::OrderNode& n = pool_[idx];
            n.id = id;
            n.qty = remaining;
            n.price = px;
            n.participant = participant;
            n.side = side;
            push_back(*store(side).find_or_create(px), idx);
            ids_.insert(id, idx);
        } else {
            emit(sink, Event::canceled(ts, id, side, px, remaining, CancelReason::Unfilled));
        }
    }

    template <class Sink>
    void on_new(const Command& c, Sink& sink) {
        // [SEM §2] validation order is part of the spec.
        if (c.order_id == 0)
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::InvalidOrderId));
        if (c.qty.is_zero())
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::InvalidQuantity));
        const bool market = c.order_type == OrderType::Market;
        if (!market && !config_.price_ok(c.price)) {
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::InvalidPrice));
        }
        if (ids_.find(c.order_id) != kNil) {
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::DuplicateOrderId));
        }
        if (pool_.size() >= config_.max_open_orders) {
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::CapacityExceeded));
        }

        const Price px = market ? Price{} : c.price;
        emit(sink, Event::accepted(c.ts, c.order_id, c.side, c.order_type, px, c.qty));
        match_and_rest(sink, c.ts, c.order_id, c.participant, c.side, c.order_type, px, c.qty);
    }

    // Removes a resting order from its level (erasing the level if it empties) and frees it.
    void remove_resting(std::uint32_t idx) {
        const book::OrderNode& n = pool_[idx];
        Store& own = store(n.side);
        Level& level = own.at(n.price);  // invariant: a resting order's level exists
        level.total -= n.qty;
        unlink(level, idx);
        if (level.count == 0)
            own.erase(n.price);
        ids_.erase(n.id);
        pool_.release(idx);
    }

    template <class Sink>
    void on_cancel(const Command& c, Sink& sink) {
        const std::uint32_t idx = ids_.find(c.order_id);  // [SEM §10]
        if (idx == kNil)
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::UnknownOrder));
        const book::OrderNode n = pool_[idx];
        remove_resting(idx);
        emit(sink,
             Event::canceled(c.ts, n.id, n.side, n.price, n.qty, CancelReason::UserRequested));
    }

    template <class Sink>
    void on_replace(const Command& c, Sink& sink) {
        // [SEM §11] validation order: unknown id, quantity, price.
        const std::uint32_t idx = ids_.find(c.order_id);
        if (idx == kNil)
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::UnknownOrder));
        if (c.qty.is_zero())
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::InvalidQuantity));
        if (!config_.price_ok(c.price))
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::InvalidPrice));

        const book::OrderNode old = pool_[idx];
        emit(sink, Event::replaced(c.ts, old.id, old.side, old.price, old.qty, c.price, c.qty));

        if (c.price == old.price && c.qty <= old.qty) {  // [SEM §11.3] keeps time priority
            store(old.side).at(old.price).total -= old.qty - c.qty;
            pool_[idx].qty = c.qty;
            return;
        }
        remove_resting(idx);  // [SEM §11.3] loses priority: re-enter as a fresh Limit order
        match_and_rest(sink, c.ts, old.id, old.participant, old.side, OrderType::Limit, c.price,
                       c.qty);
    }

    void collect(const Store& s, std::vector<LevelInfo>& out) const {
        s.for_each_level([&](const Level& level) {
            LevelInfo info;
            info.price = level.price;
            info.total = level.total;
            for (std::uint32_t i = level.head; i != kNil; i = pool_[i].next) {
                const book::OrderNode& n = pool_[i];
                info.queue.push_back(QueueEntry{n.id, n.participant, n.qty});
            }
            out.push_back(std::move(info));
            return true;
        });
    }

    BookConfig config_;
    book::OrderPool pool_;
    book::IdMap ids_;
    Store bids_;
    Store asks_;
    SeqNo seq_ = 0;
};

using SortedVectorEngine = FastEngine<book::SortedVectorLevels>;
using LadderEngine = FastEngine<book::LadderLevels>;

// The level store chosen in docs/design/orderbook.md (decision rule applied to committed results).
using DefaultEngine = LadderEngine;

}  // namespace bistlab::matching
