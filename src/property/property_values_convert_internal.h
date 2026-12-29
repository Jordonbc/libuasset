// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "property/property_values_detail.h"

namespace libuasset::value_detail {

/** Target integer or floating numeric descriptor used by conversion. */
struct NumericSpec {
    NumericKind kind = NumericKind::int32;
    std::uint32_t node_kind = GValueKindInt32;
    std::size_t width = 4U;
    bool is_signed = true;
    bool is_floating = false;
};

/** Maps a property type name to its numeric target descriptor. */
bool numeric_spec_for_name(std::string_view name, NumericSpec& out) noexcept;

/** Shared context and small helpers for recursive load-time value conversion. */
struct ConvertContext {
    const Package& package;
    DecodedPropertyValue& document;
    Diagnostics& diagnostics;
    EnumSchemaResolver enum_resolver;
    ParseLimits limits;

    /** Appends owned text with the snapshot budget check. */
    Status set_text(ValueTextSpan& slot, std::string_view text) const {
        constexpr std::size_t kConvertTextLimit = 4U << 20;
        if (text.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) ||
            document.text_pool.size() + text.size() > kConvertTextLimit) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Converted value text budget exceeded",
                                              "property-convert"));
        }
        const ValueTextSpan span{static_cast<std::uint32_t>(document.text_pool.size()),
                                 static_cast<std::uint32_t>(text.size())};
        document.text_pool.insert(document.text_pool.end(), text.begin(), text.end());
        slot = span;
        return {};
    }

    /** True when a stored span equals an expected literal. */
    bool span_equals(const ValueTextSpan& span, std::string_view expected) const {
        if (span.offset > document.text_pool.size() ||
            span.length > document.text_pool.size() - span.offset ||
            span.length != expected.size()) {
            return false;
        }
        return std::equal(expected.begin(), expected.end(),
                          document.text_pool.begin() + span.offset);
    }

    /** Updates a node's type text when the rendered destination differs. */
    Status set_type_text(DecodedValueNode& node, const PropertyTypeSpec& type) const {
        const std::string rendered = render_property_type(type);
        if (span_equals(node.type_text, rendered)) {
            return {};
        }
        return set_text(node.type_text, rendered);
    }

    /** Records one non-fatal conversion warning. */
    void warn(const char* message, std::uint64_t offset) const {
        diagnostics.warning(ErrorCategory::none, message, "property-convert", true, offset);
    }

    /** Records one lossy conversion warning. */
    void warn_lossy(const char* message, std::uint64_t offset) const {
        diagnostics.warning(ErrorCategory::malformed_property, message, "property-convert", true,
                            offset);
    }
};

/** Converts the current numeric node to a numeric destination type. */
Status convert_numeric(ConvertContext const& context, DecodedValueNode& node,
                       const NumericSpec& destination, bool& changed);

/** Converts a numeric or plain-byte node to plain ByteProperty (uint8). */
Status convert_to_plain_byte(ConvertContext const& context, DecodedValueNode& node, bool& changed);

/** Converts one node recursively to the destination type descriptor. */
Status convert_node(ConvertContext const& context, std::uint32_t node_index,
                    const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                    std::size_t depth, bool& changed);

/** Converts a container node recursively, including override record sections. */
Status convert_container_node(ConvertContext const& context, std::uint32_t node_index,
                              const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                              std::size_t depth, bool& changed);

/** Extracts the struct name from a StructProperty type descriptor. */
bool struct_type_name(const PropertyTypeSpec& type, std::string& out);

/** Converts a struct node between compatible core precision variants. */
Status convert_struct(ConvertContext const& context, std::uint32_t node_index,
                      const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                      bool& changed);

/** True for an EnumProperty or enum-backed ByteProperty stored descriptor. */
bool is_enum_descriptor(const PropertyTypeSpec& type) noexcept;

/** Converts an EnumProperty/enum-backed byte node to a numeric or plain byte type. */
Status convert_enum_to_numeric(ConvertContext const& context, DecodedValueNode& node,
                               const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                               bool& changed);

/** Converts a numeric or plain byte node to an EnumProperty/enum-backed byte type. */
Status convert_numeric_to_enum(ConvertContext const& context, DecodedValueNode& node,
                               const PropertyTypeSpec& destination, bool& changed);

/**
 * Validates a same-name enum/byte conversion descriptor pair. Fails closed when
 * enum identity paths or modern underlying descriptors differ, or when a
 * legacy strong enum lacks a caller schema or a supplied schema contradicts a
 * declared underlying storage.
 */
Status validate_enum_noop_conversion(const ConvertContext& context, const PropertyTypeSpec& stored,
                                     const PropertyTypeSpec& destination, std::uint64_t offset);

/**
 * Resolves, validates and builds the enum schema for one converted destination.
 * Fails when no resolver is present, the destination lacks an enum type path,
 * the resolver returns no schema, or the schema is invalid.
 */
Status resolve_enum_conversion_schema(const Package& package, const EnumSchemaResolver& resolver,
                                      const PropertyTypeSpec& destination,
                                      EnumSchemaDefinition& schema_out, EnumSchemaIndex& index);

/**
 * Builds canonical stored enum entry text for a converted numeric value.
 * Returns schema_unresolved when a flag value cannot be expressed canonically.
 */
Status canonical_enum_entry_name(const EnumSchemaIndex& index, const EnumSchemaDefinition& schema,
                                 std::int64_t value, std::string& out);

/**
 * Validates a converted destination descriptor and encodes the converted leaf
 * value bytes using the shared scalar, string, name, enum and text codecs.
 * The document's root node must carry a resolved converted value.
 */
Status encode_converted_property_value(const Package& package, const PropertyTypeSpec& destination,
                                       const DecodedPropertyValue& document,
                                       const EnumSchemaResolver& resolver,
                                       std::vector<std::uint8_t>& value_out);

/**
 * Builds the destination tag descriptor for a converted property, preserving
 * the source slot identity fields and rejecting unsupported source framing.
 * Modern tags emit the complete destination type tree; legacy tags emit the
 * legacy type/enum names. All required names must already exist.
 */
Status build_converted_property_tag(const Package& package, const PropertyTypeSpec& destination,
                                    const TaggedPropertyTag& source, ConvertedPropertyTag& out);

} // namespace libuasset::value_detail
