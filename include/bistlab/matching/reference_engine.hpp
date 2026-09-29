#pragma once

// The slow, obviously-correct reference matching engine. It exists to be the oracle for the fast
// engine: correctness by simplicity, not speed. There is one flat vector of resting orders and
// every query is a linear scan; time priority is an explicit arrival counter. Do not optimize it.
//
// Every rule below cites docs/design/matching-semantics.md as [SEM §x].

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "bistlab/matching/types.hpp"

namespace bistlab::matching {

class ReferenceEngine {
public:
    struct Resting {
        OrderId id = 0;
        ParticipantId participant = 0;
        Side side = Side::Buy;
        Price price;
        Quantity qty;               // open (remaining) quantity
        std::uint64_t arrival = 0;  // time priority: smaller = earlier [SEM §4]
    };

    explicit ReferenceEngine(BookConfig config) : config_(std::move(config)) {}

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

    [[nodiscard]] const BookConfig& config() const { return config_; }
    [[nodiscard]] SeqNo last_seq() const { return seq_; }

    // Views used by the fuzz generator and tests.
    [[nodiscard]] std::size_t resting_count() const { return orders_.size(); }
    [[nodiscard]] const Resting& resting_at(std::size_t i) const { return orders_[i]; }
    [[nodiscard]] std::optional<Price> best_bid() const { return best_price(Side::Buy); }
    [[nodiscard]] std::optional<Price> best_ask() const { return best_price(Side::Sell); }

    [[nodiscard]] BookSnapshot snapshot() const {
        BookSnapshot snap;
        build_side(Side::Buy, snap.bids);
        build_side(Side::Sell, snap.asks);
        return snap;
    }

private:
    template <class Sink>
    void emit(Sink& sink, Event e) {
        e.seq = ++seq_;  // [SEM §7] one sequence number per event, no gaps
        sink(static_cast<const Event&>(e));
    }

    [[nodiscard]] std::optional<std::size_t> find(OrderId id) const {
        for (std::size_t i = 0; i < orders_.size(); ++i) {
            if (orders_[i].id == id)
                return i;
        }
        return std::nullopt;
    }

    // True if `resting` (on the opposite side) is at a price the incoming order accepts [SEM §5].
    static bool acceptable(Side incoming_side, bool bounded, Price limit, Price resting) {
        if (!bounded)
            return true;  // Market
        return incoming_side == Side::Buy ? resting <= limit : resting >= limit;
    }

    // True if `a` has priority over `b` on the same side: better price first, then earlier [SEM
    // §4].
    static bool has_priority(const Resting& a, const Resting& b) {
        if (a.price != b.price)
            return a.side == Side::Buy ? a.price > b.price : a.price < b.price;
        return a.arrival < b.arrival;
    }

    // The resting order the incoming order trades against next, if any [SEM §5].
    [[nodiscard]] std::optional<std::size_t> best_opposite(Side incoming_side, bool bounded,
                                                           Price limit) const {
        std::optional<std::size_t> best;
        for (std::size_t i = 0; i < orders_.size(); ++i) {
            const Resting& r = orders_[i];
            if (r.side == incoming_side)
                continue;
            if (!acceptable(incoming_side, bounded, limit, r.price))
                continue;
            if (!best || has_priority(r, orders_[*best]))
                best = i;
        }
        return best;
    }

    [[nodiscard]] std::optional<Price> best_price(Side side) const {
        std::optional<Price> best;
        for (const Resting& r : orders_) {
            if (r.side != side)
                continue;
            if (!best || (side == Side::Buy ? r.price > *best : r.price < *best))
                best = r.price;
        }
        return best;
    }

    // [SEM §5.3] A Fok order is filled only if the whole quantity is available at acceptable
    // prices ahead of any resting order of its own participant.
    [[nodiscard]] bool fok_fillable(Side side, ParticipantId participant, Price limit,
                                    Quantity qty) const {
        std::vector<Resting> eligible;
        for (const Resting& r : orders_) {
            if (r.side != side && acceptable(side, true, limit, r.price))
                eligible.push_back(r);
        }
        std::sort(eligible.begin(), eligible.end(), has_priority);
        Quantity available;
        for (const Resting& r : eligible) {
            if (r.participant == participant)
                return false;  // self-trade prevention would stop us
            available += r.qty;
            if (available >= qty)
                return true;
        }
        return false;
    }

    // [SEM §5] Match `qty` of an already-accepted (or re-entering) order, then rest or cancel the
    // remainder. `px` is zero for Market.
    template <class Sink>
    void match_and_rest(Sink& sink, Timestamp ts, OrderId id, ParticipantId participant, Side side,
                        OrderType type, Price px, Quantity qty) {
        const bool bounded = type != OrderType::Market;

        if (type == OrderType::Fok && !fok_fillable(side, participant, px, qty)) {
            emit(sink, Event::canceled(ts, id, side, px, qty, CancelReason::FokUnfillable));
            return;
        }

        Quantity remaining = qty;
        while (!remaining.is_zero()) {
            const auto idx = best_opposite(side, bounded, px);
            if (!idx)
                break;
            Resting& r = orders_[*idx];

            if (r.participant == participant) {  // [SEM §6] cancel-newest self-trade prevention
                emit(sink, Event::canceled(ts, id, side, px, remaining,
                                           CancelReason::SelfTradePrevented));
                remaining = Quantity{};
                break;
            }

            const Quantity traded = Quantity::min(remaining, r.qty);
            emit(sink, Event::trade(ts, id, r.id, side, r.price, traded));  // at the resting price
            r.qty -= traded;
            remaining -= traded;
            if (r.qty.is_zero())
                orders_.erase(orders_.begin() + static_cast<std::ptrdiff_t>(*idx));
        }

        if (remaining.is_zero())
            return;

        if (type ==
            OrderType::Limit) {  // [SEM §3] only Limit orders rest, at the back of the queue
            orders_.push_back(Resting{id, participant, side, px, remaining, next_arrival_++});
        } else {  // Market or Ioc remainder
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
        if (find(c.order_id))
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::DuplicateOrderId));
        if (orders_.size() >= config_.max_open_orders) {
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::CapacityExceeded));
        }

        const Price px = market ? Price{} : c.price;  // [SEM §3] Market carries no price
        emit(sink, Event::accepted(c.ts, c.order_id, c.side, c.order_type, px, c.qty));
        match_and_rest(sink, c.ts, c.order_id, c.participant, c.side, c.order_type, px, c.qty);
    }

    template <class Sink>
    void on_cancel(const Command& c, Sink& sink) {
        const auto idx = find(c.order_id);  // [SEM §10]
        if (!idx)
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::UnknownOrder));
        const Resting r = orders_[*idx];
        orders_.erase(orders_.begin() + static_cast<std::ptrdiff_t>(*idx));
        emit(sink,
             Event::canceled(c.ts, r.id, r.side, r.price, r.qty, CancelReason::UserRequested));
    }

    template <class Sink>
    void on_replace(const Command& c, Sink& sink) {
        // [SEM §11] validation order: unknown id, quantity, price.
        const auto idx = find(c.order_id);
        if (!idx)
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::UnknownOrder));
        if (c.qty.is_zero())
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::InvalidQuantity));
        if (!config_.price_ok(c.price))
            return emit(sink, Event::rejected(c.ts, c.order_id, RejectReason::InvalidPrice));

        const Resting old = orders_[*idx];
        emit(sink, Event::replaced(c.ts, old.id, old.side, old.price, old.qty, c.price, c.qty));

        if (c.price == old.price && c.qty <= old.qty) {  // [SEM §11.2] keeps time priority
            orders_[*idx].qty = c.qty;
            return;
        }
        // [SEM §11.3] otherwise the order loses priority: re-enter it as a fresh Limit order with
        // the same id and participant. It may match immediately; the rest goes to the queue back.
        orders_.erase(orders_.begin() + static_cast<std::ptrdiff_t>(*idx));
        match_and_rest(sink, c.ts, old.id, old.participant, old.side, OrderType::Limit, c.price,
                       c.qty);
    }

    void build_side(Side side, std::vector<LevelInfo>& out) const {
        std::map<Price, std::vector<const Resting*>> by_price;
        for (const Resting& r : orders_) {
            if (r.side == side)
                by_price[r.price].push_back(&r);
        }
        for (auto& [price, list] : by_price) {
            std::sort(list.begin(), list.end(),
                      [](const Resting* a, const Resting* b) { return a->arrival < b->arrival; });
            LevelInfo level;
            level.price = price;
            for (const Resting* r : list) {
                level.queue.push_back(QueueEntry{r->id, r->participant, r->qty});
                level.total += r->qty;
            }
            out.push_back(std::move(level));
        }
        if (side == Side::Buy)
            std::reverse(out.begin(), out.end());  // best (highest) bid first
    }

    BookConfig config_;
    std::vector<Resting> orders_;
    std::uint64_t next_arrival_ = 1;
    SeqNo seq_ = 0;
};

}  // namespace bistlab::matching
