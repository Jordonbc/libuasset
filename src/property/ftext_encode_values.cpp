// SPDX-License-Identifier: MPL-2.0

#include "property/ftext_encode_internal.h"

#include <cstdint>
#include <span>
#include <utility>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "property/ftext_decode_util.h"
#include "property/ftext_value_internal.h"

namespace libuasset::ftext_encode_detail {
namespace {

using libuasset::value_detail::DecodeState;

constexpr std::uint8_t GGateAuto = ftext_detail::kGateAuto;
constexpr std::uint8_t GGateAbsent = ftext_detail::kGateAbsent;
constexpr std::uint8_t GGatePresent = ftext_detail::kGatePresent;

/** Builds decoder state aligned with the package byte order. */
void prepare_state(DecodeState& state, const Package& package) {
    state.byte_swapped = package.byte_swapped;
    state.doc.byte_swapped = package.byte_swapped;
}

} // namespace

Status resolve_encode_gate(std::uint8_t gate, const char* message, bool& out) {
    if (!ftext_detail::valid_gate(gate)) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument, "FText gate value is outside 0..2"));
    }
    if (gate == GGatePresent) {
        out = true;
        return {};
    }
    if (gate == GGateAbsent) {
        out = false;
        return {};
    }
    return std::unexpected(encode_error(ErrorCategory::schema_unresolved, message));
}

Status validate_fstring_limits(const FString& value, const ParseLimits& limits) {
    if (value.stored_character_units() > limits.max_string_characters) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "FText FString field exceeds the string limit"));
    }
    return {};
}

Status write_fstring_field(BinaryWriter& writer, const FString& value, const ParseLimits& limits) {
    const Status checked = validate_fstring_limits(value, limits);
    if (!checked) {
        return checked;
    }
    const Status written = writer.write_fstring(value);
    if (!written) {
        return std::unexpected(written.error());
    }
    return {};
}

Status write_name_ref_field(BinaryWriter& writer, const Package& package, NameRef ref) {
    if (!package.names.validate_reference(ref, package.limits)) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "FText FName reference is outside the name table"));
    }
    writer.write_name_ref(ref);
    return {};
}

Status validate_nested_text(const Package& package, std::span<const std::uint8_t> wire,
                            const Gate& gates, std::size_t depth) {
    if (wire.empty()) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument, "Nested FText wire record is empty"));
    }
    if (depth > effective_max_value_depth(package.limits)) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            "FText nesting exceeds the configured depth"));
    }
    DecodeState state(package, package.limits);
    prepare_state(state, package);
    BinaryReader reader(wire, package.byte_swapped);
    const ValueResult<std::uint32_t> root = ftext_detail::decode_text_value_with_gates(
        state, reader, 0U, ftext_detail::leaf_type("TextProperty"), GValueNoIndex, GValueRoleRoot,
        depth, gates);
    if (!root) {
        return std::unexpected(root.error());
    }
    if (!reader.at_end()) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            "Trailing bytes in nested FText wire record"));
    }
    return {};
}

Status validate_argument_value(const Package& package, std::span<const std::uint8_t> wire,
                               const Gate& gates, std::size_t depth) {
    if (wire.empty()) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "FFormatArgumentValue wire record is empty"));
    }
    if (depth > effective_max_value_depth(package.limits)) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            "FText argument nesting exceeds the configured depth"));
    }
    DecodeState state(package, package.limits);
    prepare_state(state, package);
    BinaryReader reader(wire, package.byte_swapped);
    const ValueResult<std::uint32_t> root = ftext_detail::decode_format_argument_value(
        state, reader, 0U, GValueNoIndex, GValueRoleRoot, depth, gates);
    if (!root) {
        return std::unexpected(root.error());
    }
    if (!reader.at_end()) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            "Trailing bytes in FFormatArgumentValue wire record"));
    }
    return {};
}

Status validate_argument_data(const Package& package, std::span<const std::uint8_t> wire,
                              const Gate& gates, std::size_t depth) {
    if (wire.empty()) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "FFormatArgumentData wire record is empty"));
    }
    if (depth > effective_max_value_depth(package.limits)) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            "FText argument nesting exceeds the configured depth"));
    }
    DecodeState state(package, package.limits);
    prepare_state(state, package);
    BinaryReader reader(wire, package.byte_swapped);
    const ValueResult<std::uint32_t> root = ftext_detail::decode_format_argument_data(
        state, reader, 0U, GValueNoIndex, GValueRoleRoot, depth, gates);
    if (!root) {
        return std::unexpected(root.error());
    }
    if (!reader.at_end()) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            "Trailing bytes in FFormatArgumentData wire record"));
    }
    return {};
}

} // namespace libuasset::ftext_encode_detail
