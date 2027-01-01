// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "core/error.h"
#include "format/binary_types.h"
#include "property/ftext_value_internal.h"

namespace libuasset::ftext_detail {

inline constexpr const char* GTextSection = "ftext-value";

inline Error malformed(const char* message, std::uint64_t offset) {
    return make_error(ErrorCategory::malformed_property, message, GTextSection, offset);
}

inline Error unresolved(const char* message, std::uint64_t offset) {
    return make_error(ErrorCategory::schema_unresolved, message, GTextSection, offset);
}

inline Error normalized(Error error) {
    return value_detail::normalize_value_error(std::move(error));
}

/** Decodes one complete FString wire value into its UTF-8 text. */
inline ValueResult<std::string> decode_fstring_wire_text(std::span<const std::uint8_t> wire,
                                                         bool byte_swapped,
                                                         const ParseLimits& limits) {
    BinaryReader reader(wire, byte_swapped);
    const ValueResult<FString> parsed = reader.read_fstring(limits);
    if (!parsed)
        return std::unexpected(normalized(parsed.error()));
    if (!reader.at_end())
        return std::unexpected(malformed("FString wire value has trailing bytes", 0U));
    return parsed->to_utf8();
}

inline bool valid_gate(std::uint8_t gate) noexcept {
    return gate == kGateAuto || gate == kGateAbsent || gate == kGatePresent;
}

inline Status resolve_gate(std::uint8_t gate, bool provable, bool value,
                           const char* unresolved_message, std::uint64_t offset, bool& out) {
    if (!valid_gate(gate))
        return std::unexpected(malformed("FText gate value is outside 0..2", offset));
    if (gate == kGatePresent) {
        out = true;
        return {};
    }
    if (gate == kGateAbsent) {
        out = false;
        return {};
    }
    if (!provable)
        return std::unexpected(unresolved(unresolved_message, offset));
    out = value;
    return {};
}

} // namespace libuasset::ftext_detail
