// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/error.h"
#include "format/binary_io.h"
#include "property/property_values_detail.h"

namespace libuasset::ftext_detail {

using DecodeState = value_detail::DecodeState;

/** C-neutral NamedFormat argument-key decoder; adapters translate public hooks. */
using NamedFormatKeyDecoderCallback = Status (*)(void* user_data,
                                                 std::span<const std::uint8_t> wire,
                                                 std::string& key_text, std::size_t& consumed,
                                                 const char* section, std::uint64_t offset);

/** Caller-supplied NamedFormat key decoding context used by the FText decoder. */
struct NamedFormatKeyDecoder {
    /** Opaque caller pointer passed unchanged to the callback. */
    void* user_data = nullptr;
    /** Required callback when NamedFormat arguments are decoded. */
    NamedFormatKeyDecoderCallback callback = nullptr;

    /** True when a key decoder has been configured. */
    bool present() const noexcept {
        return callback != nullptr;
    }
};

/** Tri-state choice for an FText layout gate that the specification names
 * without a usable numeric/version value. Zero resolves only when specified
 * data unambiguously determines the layout and otherwise returns
 * schema_unresolved; one selects the absent form; two selects the present
 * form. */
enum GateValue : std::uint8_t { kGateAuto = 0, kGateAbsent = 1, kGatePresent = 2 };

/** Caller-supplied or derived FText layout gates. */
struct DecodeGates {
    std::uint8_t legacy_namespace_key = kGateAuto;
    std::uint8_t argument_name_is_fstring = kGateAuto;
    std::uint8_t argument_data_has_variant_type = kGateAuto;
    std::uint8_t argument_data_int64_support = kGateAuto;
    std::uint8_t options_always_sign = kGateAuto;
    std::uint8_t currency_code_present = kGateAuto;
    std::uint8_t argument_data_uint64_support = kGateAuto;
    NamedFormatKeyDecoder named_format_key_decoder{};
};

/** Builds a leaf property type descriptor by type name. */
PropertyTypeSpec leaf_type(std::string_view name);

/** Creates a named structural node attached to a valid parent. */
ValueResult<std::uint32_t> create_named_node(DecodeState& state, std::uint32_t parent,
                                             std::uint32_t kind, std::uint32_t role,
                                             std::string_view field_name,
                                             std::string_view type_name);

/** Decodes and attaches one generic 4-byte archive boolean field. */
ValueResult<std::uint32_t> decode_archive_bool_field(DecodeState& state, BinaryReader& reader,
                                                     std::uint64_t base_offset,
                                                     std::uint32_t parent,
                                                     std::string_view field_name);

/** Decodes one typed field, routing nested TextProperty values through the
 * same explicit gates. */
ValueResult<std::uint32_t> decode_typed_field(DecodeState& state, BinaryReader& reader,
                                              std::uint64_t base_offset, std::uint32_t parent,
                                              std::uint32_t role, std::string_view field_name,
                                              const PropertyTypeSpec& type, std::size_t depth,
                                              const DecodeGates& gates);

/** Decodes one FFormatArgumentValue record. */
ValueResult<std::uint32_t> decode_format_argument_value(DecodeState& state, BinaryReader& reader,
                                                        std::uint64_t base_offset,
                                                        std::uint32_t parent, std::uint32_t role,
                                                        std::size_t depth,
                                                        const DecodeGates& gates);

/** Decodes one FFormatArgumentData record. */
ValueResult<std::uint32_t> decode_format_argument_data(DecodeState& state, BinaryReader& reader,
                                                       std::uint64_t base_offset,
                                                       std::uint32_t parent, std::uint32_t role,
                                                       std::size_t depth, const DecodeGates& gates);

/** Decodes one FNumberFormattingOptions record and attaches it to parent. */
Status decode_number_options(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                             std::uint32_t parent, std::size_t depth, const DecodeGates& gates);

/** Decodes the common AsNumber/AsPercent/AsCurrency fields. */
Status decode_number_common(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                            std::uint32_t root, std::size_t depth, const DecodeGates& gates);

/** Decodes NamedFormat pair count/arguments after FormatText. */
Status decode_named_format_arguments(DecodeState& state, BinaryReader& reader,
                                     std::uint64_t base_offset, std::uint32_t root,
                                     std::size_t depth, const DecodeGates& gates);

/** Decodes one pre-FTEXT_HISTORY legacy top-level FText value. */
ValueResult<std::uint32_t> decode_legacy_text_value(DecodeState& state, BinaryReader& reader,
                                                    std::uint64_t base_offset, std::uint32_t parent,
                                                    std::uint32_t role, const DecodeGates& gates);

/** Decodes one FText value with explicit/derived layout gates. */
ValueResult<std::uint32_t>
decode_text_value_with_gates(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                             const PropertyTypeSpec& type, std::uint32_t parent, std::uint32_t role,
                             std::size_t depth, const DecodeGates& gates);

} // namespace libuasset::ftext_detail
