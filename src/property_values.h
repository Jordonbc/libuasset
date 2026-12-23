#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "enum_schema.h"
#include "error.h"
#include "libuasset/libuasset_numeric.h"
#include "package.h"
#include "properties.h"
#include "versioning.h"

namespace libuasset {

/** Maximum saved bytes for one decoded property value snapshot. */
inline constexpr std::size_t GValueMaxBytes = 8U << 20;
/** Maximum nodes materialized for one decoded property value tree. */
inline constexpr std::size_t GValueMaxNodes = GDefaultMaxValueNodes;
/** Maximum recursion depth for decoded property values. */
inline constexpr std::size_t GValueMaxDepth = GDefaultMaxValueDepth;
/** Maximum string payload budget across one decoded property value. */
inline constexpr std::size_t GValueMaxStringBytes = 4U << 20;
/** Maximum number of characters in one decoded FText key. */
inline constexpr std::size_t GValueMaxTextArguments = 4096U;

/** Span into the owned text pool of a decoded property value. */
struct ValueTextSpan {
    /** Byte offset in DecodedPropertyValue::text_pool. */
    std::uint32_t offset = 0;
    /** Byte length in text_pool. */
    std::uint32_t length = 0;
};

/** Internal decoded value node; mirrors the public lu_value_node_info record. */
struct DecodedValueNode {
    std::uint32_t kind = 0;
    std::uint32_t role = 0;
    std::uint32_t flags = 0;
    std::uint32_t parent_index = UINT32_MAX;
    std::uint32_t first_child = UINT32_MAX;
    std::uint32_t next_sibling = UINT32_MAX;
    std::uint32_t child_count = 0;
    /** Internal tail of the sibling chain; not exposed through the C ABI. */
    std::uint32_t last_child = UINT32_MAX;
    std::uint64_t value_offset = 0;
    std::uint64_t value_size = 0;
    std::uint64_t payload_offset = 0;
    std::uint64_t payload_size = 0;
    std::uint64_t element_count = 0;
    NameRef property_name{};
    NameRef name_ref{};
    std::int32_t array_index = 0;
    std::uint8_t property_guid[16] = {};
    std::int32_t table_index = -1;
    std::int32_t package_index = 0;
    lu_numeric_value numeric{};
    std::uint8_t byte_value = 0;
    std::uint8_t boolean = 0;
    std::uint32_t text_flags = 0;
    std::int8_t text_history = 0;
    std::uint32_t string_form = 0;
    std::uint32_t string_swapped = 0;
    std::uint64_t string_units = 0;
    bool has_property_name = false;
    bool has_name_ref = false;
    bool has_array_index = false;
    bool has_property_guid = false;
    bool has_package_index = false;
    bool has_text_history = false;
    bool has_soft_path_names = false;
    /** True when legacy_struct_guid holds a tag struct GUID. */
    bool has_legacy_struct_guid = false;
    /** Legacy struct GUID bytes in native A, B, C, D word order. */
    std::uint8_t legacy_struct_guid[16] = {};
    /** True when the modern struct type tree carried a GUID child. */
    bool has_type_tree_struct_guid = false;
    /** Modern struct type-tree GUID child FName text. */
    ValueTextSpan type_tree_struct_guid_text{};
    std::uint8_t modern_tag = 0;
    std::uint8_t raw_tag_flags = 0;
    std::uint8_t has_tag_extensions = 0;
    std::uint8_t extension_mask = 0;
    std::uint8_t has_overridable_information = 0;
    std::uint8_t overridden_property_operation = 0;
    std::uint8_t experimental_overridable_logic = 0;
    std::uint8_t has_external_objects = 0;
    std::uint8_t experimental_external_objects = 0;
    NameRef soft_package_name{};
    NameRef soft_asset_name{};
    ValueTextSpan property_name_text{};
    ValueTextSpan type_text{};
    ValueTextSpan name_text{};
    /** Decoded string bytes for string nodes (raw ANSI or UTF-8). */
    ValueTextSpan string_text{};
    ValueTextSpan reference_path{};
    ValueTextSpan sub_path{};
};

/** Owned, package-independent snapshot of one decoded property value. */
struct DecodedPropertyValue {
    /** True when the source package uses byte-swapped encoding. */
    bool byte_swapped = false;
    /** Depth-first nodes; node zero is always the root. */
    std::vector<DecodedValueNode> nodes;
    /** All owned resolved property/type/reference text. */
    std::vector<char> text_pool;
    /** Exact copy of the selected property's value region. */
    std::vector<std::uint8_t> value_bytes;
    /** Non-fatal decoding and conversion diagnostics in discovery order. */
    std::vector<Diagnostic> diagnostics;
};

/** Recursive type descriptor built from a modern or legacy tag. */
struct PropertyTypeSpec {
    /** Root type name text. */
    std::string name;
    /** Parameter type children in serialized order. */
    std::vector<PropertyTypeSpec> children;
    /** True when the type came from a legacy tag. */
    bool legacy = false;
    /** True when a legacy struct tag carried a GUID. */
    bool has_legacy_struct_guid = false;
    /** Legacy struct GUID when present. */
    Guid legacy_struct_guid{};
};

/**
 * Decodes one tagged property value from its exact stored value region.
 *
 * The output owns its copy of value_bytes. Structurally bounded but
 * unsupported values become a single LU_VALUE_UNKNOWN root preserving bytes.
 * Malformed known values return malformed_property without partial output.
 */
ValueResult<DecodedPropertyValue>
decode_tagged_property_value(const Package& package, const TaggedPropertyTag& tag,
                             std::span<const std::uint8_t> value_bytes, const ParseLimits& limits);

/**
 * Decodes one tagged property value using an optional caller enum schema
 * resolver. Behavior matches decode_tagged_property_value; a present resolver
 * may additionally attach numeric values to enum nodes.
 */
ValueResult<DecodedPropertyValue>
decode_tagged_property_value_with_resolver(const Package& package, const TaggedPropertyTag& tag,
                                           std::span<const std::uint8_t> value_bytes,
                                           const ParseLimits& limits,
                                           const EnumSchemaResolver& resolver);

} // namespace libuasset
