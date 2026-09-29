#include "bistlab/matching/event_io.hpp"

#include <sstream>

namespace bistlab::matching {

const char* to_string(Side v) {
    return v == Side::Buy ? "Buy" : "Sell";
}

const char* to_string(OrderType v) {
    switch (v) {
        case OrderType::Limit:
            return "Limit";
        case OrderType::Market:
            return "Market";
        case OrderType::Ioc:
            return "Ioc";
        case OrderType::Fok:
            return "Fok";
    }
    return "?";
}

const char* to_string(CommandType v) {
    switch (v) {
        case CommandType::New:
            return "New";
        case CommandType::Cancel:
            return "Cancel";
        case CommandType::Replace:
            return "Replace";
    }
    return "?";
}

const char* to_string(EventType v) {
    switch (v) {
        case EventType::Accepted:
            return "Accepted";
        case EventType::Rejected:
            return "Rejected";
        case EventType::Trade:
            return "Trade";
        case EventType::Canceled:
            return "Canceled";
        case EventType::Replaced:
            return "Replaced";
    }
    return "?";
}

const char* to_string(RejectReason v) {
    switch (v) {
        case RejectReason::None:
            return "None";
        case RejectReason::InvalidOrderId:
            return "InvalidOrderId";
        case RejectReason::InvalidQuantity:
            return "InvalidQuantity";
        case RejectReason::InvalidPrice:
            return "InvalidPrice";
        case RejectReason::DuplicateOrderId:
            return "DuplicateOrderId";
        case RejectReason::CapacityExceeded:
            return "CapacityExceeded";
        case RejectReason::UnknownOrder:
            return "UnknownOrder";
    }
    return "?";
}

const char* to_string(CancelReason v) {
    switch (v) {
        case CancelReason::None:
            return "None";
        case CancelReason::UserRequested:
            return "UserRequested";
        case CancelReason::Unfilled:
            return "Unfilled";
        case CancelReason::FokUnfillable:
            return "FokUnfillable";
        case CancelReason::SelfTradePrevented:
            return "SelfTradePrevented";
    }
    return "?";
}

std::string to_string(const Command& c) {
    std::ostringstream os;
    os << to_string(c.type) << " ts=" << c.ts.unix_ns() << " id=" << c.order_id;
    switch (c.type) {
        case CommandType::New:
            os << " part=" << c.participant << ' ' << to_string(c.side) << ' '
               << to_string(c.order_type) << " px=" << c.price.to_string()
               << " qty=" << c.qty.raw();
            break;
        case CommandType::Cancel:
            break;
        case CommandType::Replace:
            os << " px=" << c.price.to_string() << " qty=" << c.qty.raw();
            break;
    }
    return os.str();
}

std::string to_string(const Event& e) {
    std::ostringstream os;
    os << '#' << e.seq << ' ' << to_string(e.type) << " ts=" << e.ts.unix_ns()
       << " id=" << e.order_id;
    switch (e.type) {
        case EventType::Accepted:
            os << ' ' << to_string(e.side) << ' ' << to_string(e.order_type)
               << " px=" << e.price.to_string() << " qty=" << e.qty.raw();
            break;
        case EventType::Rejected:
            os << " reason=" << to_string(e.reject);
            break;
        case EventType::Trade:
            os << " passive=" << e.passive_id << " aggressor_side=" << to_string(e.side)
               << " px=" << e.price.to_string() << " qty=" << e.qty.raw();
            break;
        case EventType::Canceled:
            os << ' ' << to_string(e.side) << " px=" << e.price.to_string()
               << " qty=" << e.qty.raw() << " reason=" << to_string(e.cancel);
            break;
        case EventType::Replaced:
            os << ' ' << to_string(e.side) << " old_px=" << e.old_price.to_string()
               << " old_qty=" << e.old_qty.raw() << " new_px=" << e.price.to_string()
               << " new_qty=" << e.qty.raw();
            break;
    }
    return os.str();
}

std::string to_string(const BookSnapshot& s) {
    std::ostringstream os;
    const auto dump = [&os](const char* name, const std::vector<LevelInfo>& levels) {
        os << name << ":\n";
        for (const LevelInfo& l : levels) {
            os << "  " << l.price.to_string() << " total=" << l.total.raw() << " [";
            for (const QueueEntry& q : l.queue) {
                os << " (" << q.id << " p" << q.participant << " x" << q.qty.raw() << ')';
            }
            os << " ]\n";
        }
    };
    dump("bids", s.bids);
    dump("asks", s.asks);
    return os.str();
}

namespace {

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i)
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void put_u8(std::vector<std::uint8_t>& out, std::uint8_t v) {
    out.push_back(v);
}
void put_u32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void put_i64(std::vector<std::uint8_t>& out, std::int64_t v) {
    put_u64(out, static_cast<std::uint64_t>(v));
}

}  // namespace

void serialize(const Command& c, std::vector<std::uint8_t>& out) {
    put_u8(out, static_cast<std::uint8_t>(c.type));
    put_i64(out, c.ts.unix_ns());
    put_u64(out, c.order_id);
    put_u32(out, c.participant);
    put_u8(out, static_cast<std::uint8_t>(c.side));
    put_u8(out, static_cast<std::uint8_t>(c.order_type));
    put_i64(out, c.price.raw());
    put_u64(out, c.qty.raw());
}

void serialize(const Event& e, std::vector<std::uint8_t>& out) {
    put_u8(out, static_cast<std::uint8_t>(e.type));
    put_u64(out, e.seq);
    put_i64(out, e.ts.unix_ns());
    put_u64(out, e.order_id);
    put_u64(out, e.passive_id);
    put_u8(out, static_cast<std::uint8_t>(e.side));
    put_u8(out, static_cast<std::uint8_t>(e.order_type));
    put_i64(out, e.price.raw());
    put_u64(out, e.qty.raw());
    put_i64(out, e.old_price.raw());
    put_u64(out, e.old_qty.raw());
    put_u8(out, static_cast<std::uint8_t>(e.reject));
    put_u8(out, static_cast<std::uint8_t>(e.cancel));
}

std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes) {
    std::uint64_t h = 14695981039346656037ULL;
    for (const std::uint8_t b : bytes) {
        h ^= b;
        h *= 1099511628211ULL;
    }
    return h;
}

}  // namespace bistlab::matching
