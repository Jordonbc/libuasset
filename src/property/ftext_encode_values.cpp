#include "property/ftext_encode_internal.h"
#include <libuasset/advanced/package/name_types.h>

#include <cstdint>
#include <span>
#include <utility>

#include "api/common/c_api_internal.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "property/ftext_decode_util.h"
#include "property/ftext_value_internal.h"

namespace libuasset::ftext_encode_detail {
namespace {

using libuasset::c_api_detail::set_error;
using libuasset::value_detail::DecodeState;

constexpr std::uint8_t GGateAuto = ftext_detail::kGateAuto;
constexpr std::uint8_t GGateAbsent = ftext_detail::kGateAbsent;
constexpr std::uint8_t GGatePresent = ftext_detail::kGatePresent;
constexpr std::uint8_t GRoundingModeMaximum = 6U;
constexpr std::uint8_t GReservedCount = 7U;

/** Validates a gate value is one of the tri-state constants. */
bool valid_gate(std::uint8_t value) noexcept {
    return value == GGateAuto || value == GGateAbsent || value == GGatePresent;
}

/** Builds decoder state aligned with the package byte order. */
void prepare_state(DecodeState& state, const Package& package) {
    state.byte_swapped = package.byte_swapped;
    state.doc.byte_swapped = package.byte_swapped;
}

} // namespace

Status parse_gates(const uasset_ftext_decode_gates* source, Gate& gates) {
    gates = Gate{};
    if (source == nullptr) {
        return {};
    }
    if (source->struct_size != 0U && source->struct_size < sizeof(uasset_ftext_decode_gates)) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "uasset_ftext_decode_gates.struct_size is too small"));
    }
    for (std::uint8_t index = 0U; index < GReservedCount; ++index) {
        if (source->reserved[index] != 0U) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "uasset_ftext_decode_gates.reserved bytes must be zero"));
        }
    }
    const std::uint8_t values[] = {source->legacy_namespace_key,
                                   source->argument_name_is_fstring,
                                   source->argument_data_has_variant_type,
                                   source->argument_data_int64_support,
                                   source->options_always_sign,
                                   source->currency_code_present,
                                   source->argument_data_uint64_support};
    for (const std::uint8_t value : values) {
        if (!valid_gate(value)) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "uasset_ftext_decode_gates values must be 0, 1 or 2"));
        }
    }
    if (source->named_format_hook != nullptr) {
        const uasset_ftext_named_format_hook* hook = source->named_format_hook;
        if (hook->struct_size != 0U && hook->struct_size < sizeof(uasset_ftext_named_format_hook)) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "uasset_ftext_named_format_hook.struct_size is too small"));
        }
        if (hook->decode == nullptr) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "uasset_ftext_named_format_hook.decode is required"));
        }
    }
    gates.legacy_namespace_key = source->legacy_namespace_key;
    gates.argument_name_is_fstring = source->argument_name_is_fstring;
    gates.argument_data_has_variant_type = source->argument_data_has_variant_type;
    gates.argument_data_int64_support = source->argument_data_int64_support;
    gates.options_always_sign = source->options_always_sign;
    gates.currency_code_present = source->currency_code_present;
    gates.argument_data_uint64_support = source->argument_data_uint64_support;
    gates.named_format_hook = source->named_format_hook;
    return {};
}

Status resolve_encode_gate(std::uint8_t gate, const char* message, bool& out) {
    if (!valid_gate(gate)) {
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

uasset_status copy_public_fstring(const uasset_fstring_value* value, FString& out, uasset_error* error) {
    if (value == nullptr) {
        return set_error(
            error, encode_error(ErrorCategory::invalid_argument, "FString value is required"));
    }
    return libuasset::c_api_detail::copy_public_fstring(value, out, GSection, error);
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

Status write_name_ref_field(BinaryWriter& writer, const Package& package, uasset_name_ref reference) {
    const NameRef ref{reference.index, reference.number};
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
        state, reader, 0U, ftext_detail::leaf_type("TextProperty"), UASSET_VALUE_NO_INDEX,
        UASSET_VALUE_ROLE_ROOT, depth, gates);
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
        state, reader, 0U, UASSET_VALUE_NO_INDEX, UASSET_VALUE_ROLE_ROOT, depth, gates);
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
        state, reader, 0U, UASSET_VALUE_NO_INDEX, UASSET_VALUE_ROLE_ROOT, depth, gates);
    if (!root) {
        return std::unexpected(root.error());
    }
    if (!reader.at_end()) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            "Trailing bytes in FFormatArgumentData wire record"));
    }
    return {};
}

Status validate_number_options(const uasset_number_formatting_options& options) {
    if (options.struct_size != 0U && options.struct_size < sizeof(uasset_number_formatting_options)) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument,
                         "uasset_number_formatting_options.struct_size is too small"));
    }
    if (options.always_sign > 1U || options.use_grouping > 1U ||
        options.rounding_mode > GRoundingModeMaximum || options.always_sign_serialized > 1U) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Invalid FNumberFormattingOptions value"));
    }
    if (options.always_sign_serialized == 0U && options.always_sign != 0U) {
        return std::unexpected(encode_error(
            ErrorCategory::invalid_argument,
            "Unsynchronized AlwaysSign requires always_sign_serialized to be nonzero"));
    }
    return {};
}

Status write_number_options(BinaryWriter& writer, const uasset_number_formatting_options& options,
                            bool always_sign_serialized) {
    const Status valid = validate_number_options(options);
    if (!valid) {
        return valid;
    }
    if (always_sign_serialized != (options.always_sign_serialized != 0U)) {
        return std::unexpected(encode_error(
            ErrorCategory::invalid_argument,
            "FNumberFormattingOptions AlwaysSign presence disagrees with the resolved gate"));
    }
    if (always_sign_serialized) {
        writer.write_bool32(options.always_sign != 0U);
    }
    writer.write_bool32(options.use_grouping != 0U);
    writer.write_i8(static_cast<std::int8_t>(options.rounding_mode));
    writer.write_i32(options.minimum_integral_digits);
    writer.write_i32(options.maximum_integral_digits);
    writer.write_i32(options.minimum_fractional_digits);
    writer.write_i32(options.maximum_fractional_digits);
    return {};
}

const EncodeDesc& desc_value(const uasset_ftext_encode_desc* desc) {
    return desc->value;
}

} // namespace libuasset::ftext_encode_detail
