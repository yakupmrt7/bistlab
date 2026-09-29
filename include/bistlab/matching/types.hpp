#pragma once

// Shared vocabulary of the matching engines: commands in, events out, book configuration and
// snapshots. Semantics are specified in docs/design/matching-semantics.md; comments cite it as
// [SEM §x]. Both the reference engine and the fast engine speak exactly these types.

#include <compare>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "bistlab/core/price.hpp"
#include "bistlab/core/quantity.hpp"
#include "bistlab/core/tick_table.hpp"
#include "bistlab/core/timestamp.hpp"

namespace bistlab::matching {

using OrderId = std::uint64_t;  // client-assigned, non-zero [SEM §2]
using ParticipantId = std::uint32_t;
using SeqNo = std::uint64_t;  // engine event sequence number, starts at 1 [SEM §7]

enum class Side : std::uint8_t { Buy = 0, Sell = 1 };
constexpr Side opposite(Side s) {
    return s == Side::Buy ? Side::Sell : Side::Buy;
}

// Ioc and Fok are limit-priced. Market has no price. Only Limit orders can rest [SEM §3].
enum class OrderType : std::uint8_t { Limit = 0, Market = 1, Ioc = 2, Fok = 3 };

enum class CommandType : std::uint8_t { New = 0, Cancel = 1, Replace = 2 };

enum class EventType : std::uint8_t {
    Accepted = 0,
    Rejected = 1,
    Trade = 2,
    Canceled = 3,
    Replaced = 4
};

enum class RejectReason : std::uint8_t {
    None = 0,
    InvalidOrderId,    // order id 0
    InvalidQuantity,   // quantity 0
    InvalidPrice,      // off the tick lattice or outside [min_price, max_price]
    DuplicateOrderId,  // id already resting
    CapacityExceeded,  // max_open_orders resting orders already
    UnknownOrder,      // cancel/replace of an id that is not resting
};

enum class CancelReason : std::uint8_t {
    None = 0,
    UserRequested,      // Cancel command
    Unfilled,           // remainder of a Market or Ioc order
    FokUnfillable,      // Fok order could not be filled completely
    SelfTradePrevented  // aggressor would have matched its own participant's resting order
};

// A single input. Fields that a command type does not use must be zero/default so that streams
// compare and serialize canonically; the factories below guarantee that.
struct Command {
    CommandType type = CommandType::New;
    Timestamp ts;
    OrderId order_id = 0;
    ParticipantId participant = 0;            // New only
    Side side = Side::Buy;                    // New only
    OrderType order_type = OrderType::Limit;  // New only
    Price price;                              // New (non-Market) and Replace
    Quantity qty;                             // New and Replace (new open quantity)

    static Command new_order(Timestamp ts, OrderId id, ParticipantId participant, Side side,
                             OrderType type, Price price, Quantity qty) {
        Command c;
        c.type = CommandType::New;
        c.ts = ts;
        c.order_id = id;
        c.participant = participant;
        c.side = side;
        c.order_type = type;
        c.price = price;
        c.qty = qty;
        return c;
    }
    static Command cancel(Timestamp ts, OrderId id) {
        Command c;
        c.type = CommandType::Cancel;
        c.ts = ts;
        c.order_id = id;
        return c;
    }
    static Command replace(Timestamp ts, OrderId id, Price new_price, Quantity new_qty) {
        Command c;
        c.type = CommandType::Replace;
        c.ts = ts;
        c.order_id = id;
        c.price = new_price;
        c.qty = new_qty;
        return c;
    }

    friend constexpr bool operator==(const Command&, const Command&) = default;
};

// A single output, a flat POD so logs compare and serialize canonically. Which fields are
// meaningful per type is documented in [SEM §7]; unused fields are always zero/default.
struct Event {
    EventType type = EventType::Accepted;
    SeqNo seq = 0;
    Timestamp ts;                             // timestamp of the command that caused the event
    OrderId order_id = 0;                     // the order concerned; for Trade: the aggressor
    OrderId passive_id = 0;                   // Trade: the resting order
    Side side = Side::Buy;                    // order side; for Trade: the aggressor side
    OrderType order_type = OrderType::Limit;  // Accepted only
    Price price;       // Accepted/Canceled: order price (0 for Market); Trade: trade price;
                       // Replaced: new price
    Quantity qty;      // Accepted: order qty; Trade: traded qty; Canceled: canceled qty;
                       // Replaced: new open qty
    Price old_price;   // Replaced only
    Quantity old_qty;  // Replaced only
    RejectReason reject = RejectReason::None;
    CancelReason cancel = CancelReason::None;

    static Event accepted(Timestamp ts, OrderId id, Side side, OrderType type, Price price,
                          Quantity qty) {
        Event e;
        e.type = EventType::Accepted;
        e.ts = ts;
        e.order_id = id;
        e.side = side;
        e.order_type = type;
        e.price = price;
        e.qty = qty;
        return e;
    }
    static Event rejected(Timestamp ts, OrderId id, RejectReason reason) {
        Event e;
        e.type = EventType::Rejected;
        e.ts = ts;
        e.order_id = id;
        e.reject = reason;
        return e;
    }
    static Event trade(Timestamp ts, OrderId aggressor, OrderId passive, Side aggressor_side,
                       Price price, Quantity qty) {
        Event e;
        e.type = EventType::Trade;
        e.ts = ts;
        e.order_id = aggressor;
        e.passive_id = passive;
        e.side = aggressor_side;
        e.price = price;
        e.qty = qty;
        return e;
    }
    static Event canceled(Timestamp ts, OrderId id, Side side, Price price, Quantity qty,
                          CancelReason reason) {
        Event e;
        e.type = EventType::Canceled;
        e.ts = ts;
        e.order_id = id;
        e.side = side;
        e.price = price;
        e.qty = qty;
        e.cancel = reason;
        return e;
    }
    static Event replaced(Timestamp ts, OrderId id, Side side, Price old_price, Quantity old_qty,
                          Price new_price, Quantity new_qty) {
        Event e;
        e.type = EventType::Replaced;
        e.ts = ts;
        e.order_id = id;
        e.side = side;
        e.old_price = old_price;
        e.old_qty = old_qty;
        e.price = new_price;
        e.qty = new_qty;
        return e;
    }

    friend constexpr bool operator==(const Event&, const Event&) = default;
};

// Static configuration shared by both engines; part of the semantics [SEM §2, §9].
struct BookConfig {
    TickTable ticks;
    Price min_price;                  // lowest accepted limit price (on the tick lattice)
    Price max_price;                  // highest accepted limit price (on the tick lattice)
    std::uint32_t max_open_orders{};  // capacity of resting orders

    static std::optional<BookConfig> create(TickTable ticks, Price min_price, Price max_price,
                                            std::uint32_t max_open_orders) {
        if (max_open_orders == 0 || min_price > max_price)
            return std::nullopt;
        if (!ticks.is_valid(min_price) || !ticks.is_valid(max_price))
            return std::nullopt;
        return BookConfig{std::move(ticks), min_price, max_price, max_open_orders};
    }

    // [SEM §2] a limit price is acceptable iff it is on the lattice and inside the range.
    [[nodiscard]] bool price_ok(Price p) const {
        return p >= min_price && p <= max_price && ticks.is_valid(p);
    }
    // Number of lattice points in [min_price, max_price].
    [[nodiscard]] std::int64_t tick_count() const {
        return ticks.index_of(max_price) - ticks.index_of(min_price) + 1;
    }
};

// Read-only view of the book, used to compare engines' full state [SEM §8].
struct QueueEntry {
    OrderId id = 0;
    ParticipantId participant = 0;
    Quantity qty;
    friend constexpr bool operator==(const QueueEntry&, const QueueEntry&) = default;
};
struct LevelInfo {
    Price price;
    Quantity total;                 // sum of queue quantities
    std::vector<QueueEntry> queue;  // time priority: front executes first
    friend bool operator==(const LevelInfo&, const LevelInfo&) = default;
};
struct BookSnapshot {
    std::vector<LevelInfo> bids;  // best (highest price) first
    std::vector<LevelInfo> asks;  // best (lowest price) first
    friend bool operator==(const BookSnapshot&, const BookSnapshot&) = default;
};

}  // namespace bistlab::matching
