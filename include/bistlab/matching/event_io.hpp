#pragma once

// Text formatting (for diffs/diagnostics) and canonical binary serialization (for determinism
// checks) of commands and events. The binary layout is explicit little-endian field by field, so
// it never depends on struct padding or host endianness.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "bistlab/matching/types.hpp"

namespace bistlab::matching {

const char* to_string(Side v);
const char* to_string(OrderType v);
const char* to_string(CommandType v);
const char* to_string(EventType v);
const char* to_string(RejectReason v);
const char* to_string(CancelReason v);

std::string to_string(const Command& c);
std::string to_string(const Event& e);
std::string to_string(const BookSnapshot& s);

void serialize(const Command& c, std::vector<std::uint8_t>& out);
void serialize(const Event& e, std::vector<std::uint8_t>& out);

// 64-bit FNV-1a; a compact, portable digest of a serialized log.
std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes);

}  // namespace bistlab::matching
