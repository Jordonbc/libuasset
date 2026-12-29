// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/numeric_types.h"
#include "core/versioning.h"
#include "package/package.h"
#include "property/properties.h"

namespace libuasset {

struct EnumSchemaResolver;

/** Private decoded value kind numeric values; public ABI parity is tested at the adapter. */
inline constexpr std::uint32_t GValueKindNone = 0U;
inline constexpr std::uint32_t GValueKindBool = 1U;
inline constexpr std::uint32_t GValueKindInt8 = 2U;
inline constexpr std::uint32_t GValueKindInt16 = 3U;
inline constexpr std::uint32_t GValueKindInt32 = 4U;
inline constexpr std::uint32_t GValueKindInt64 = 5U;
inline constexpr std::uint32_t GValueKindUint8 = 6U;
inline constexpr std::uint32_t GValueKindUint16 = 7U;
inline constexpr std::uint32_t GValueKindUint32 = 8U;
inline constexpr std::uint32_t GValueKindUint64 = 9U;
inline constexpr std::uint32_t GValueKindFloat = 10U;
inline constexpr std::uint32_t GValueKindDouble = 11U;
inline constexpr std::uint32_t GValueKindFstring = 12U;
inline constexpr std::uint32_t GValueKindUtf8String = 13U;
inline constexpr std::uint32_t GValueKindAnsiString = 14U;
inline constexpr std::uint32_t GValueKindName = 15U;
inline constexpr std::uint32_t GValueKindEnum = 16U;
inline constexpr std::uint32_t GValueKindText = 17U;
inline constexpr std::uint32_t GValueKindObjectRef = 18U;
inline constexpr std::uint32_t GValueKindClassRef = 19U;
inline constexpr std::uint32_t GValueKindInterfaceRef = 20U;
inline constexpr std::uint32_t GValueKindWeakObjectRef = 21U;
inline constexpr std::uint32_t GValueKindLazyObjectRef = 22U;
inline constexpr std::uint32_t GValueKindSoftObjectRef = 23U;
inline constexpr std::uint32_t GValueKindSoftClassRef = 24U;
inline constexpr std::uint32_t GValueKindDelegate = 25U;
inline constexpr std::uint32_t GValueKindMulticastInlineDelegate = 26U;
inline constexpr std::uint32_t GValueKindMulticastSparseDelegate = 27U;
inline constexpr std::uint32_t GValueKindFieldPath = 28U;
inline constexpr std::uint32_t GValueKindStruct = 29U;
inline constexpr std::uint32_t GValueKindArray = 30U;
inline constexpr std::uint32_t GValueKindSet = 31U;
inline constexpr std::uint32_t GValueKindMap = 32U;
inline constexpr std::uint32_t GValueKindMapPair = 33U;
inline constexpr std::uint32_t GValueKindOptional = 34U;
inline constexpr std::uint32_t GValueKindByteArray = 35U;
inline constexpr std::uint32_t GValueKindUnknown = 36U;
inline constexpr std::uint32_t GValueRoleRoot = 0U;
inline constexpr std::uint32_t GValueRoleElement = 1U;
inline constexpr std::uint32_t GValueRoleSetRemoval = 2U;
inline constexpr std::uint32_t GValueRoleSetElement = 3U;
inline constexpr std::uint32_t GValueRoleMapRemoval = 4U;
inline constexpr std::uint32_t GValueRoleMapEntry = 5U;
inline constexpr std::uint32_t GValueRoleMapKey = 6U;
inline constexpr std::uint32_t GValueRoleMapValue = 7U;
inline constexpr std::uint32_t GValueRoleOptionalValue = 8U;
inline constexpr std::uint32_t GValueRoleField = 9U;
inline constexpr std::uint32_t GValueRoleTextField = 10U;
inline constexpr std::uint32_t GValueRoleDelegateField = 11U;
inline constexpr std::uint32_t GValueRoleOverrideReplaced = 12U;
inline constexpr std::uint32_t GValueRoleOverrideRemoved = 13U;
inline constexpr std::uint32_t GValueRoleOverrideModified = 14U;
inline constexpr std::uint32_t GValueRoleOverrideShadowed = 15U;
inline constexpr std::uint32_t GValueRoleOverrideAdded = 16U;
inline constexpr std::uint32_t GValueRolePathSegment = 17U;
inline constexpr std::uint32_t GValueFlagOptionalPresent = 1U << 0;
inline constexpr std::uint32_t GValueFlagMapReplacesDefaults = 1U << 1;
inline constexpr std::uint32_t GValueFlagSkipped = 1U << 2;
inline constexpr std::uint32_t GValueFlagBinaryOrNative = 1U << 3;
inline constexpr std::uint32_t GValueFlagOverrideRecord = 1U << 4;
inline constexpr std::uint32_t GValueFlagUnknownFlags = 1U << 5;
inline constexpr std::uint32_t GValueFlagLegacyTag = 1U << 6;
inline constexpr std::uint32_t GValueFlagOwnerSerialized = 1U << 7;
inline constexpr std::uint32_t GValueFlagNormalizedEmpty = 1U << 8;
inline constexpr std::uint32_t GValueFlagConverted = 1U << 9;
inline constexpr std::uint32_t GValueFlagEnumResolved = 1U << 10;
/** Private string wire-form identifiers; public ABI parity is tested at the adapter. */
inline constexpr std::uint32_t GValueStringFormEmpty = 0U;
inline constexpr std::uint32_t GValueStringFormAnsi = 1U;
inline constexpr std::uint32_t GValueStringFormUtf16 = 2U;
inline constexpr std::uint32_t GValueStringFormUtf8 = 3U;
inline constexpr std::uint32_t GValueStringFormAnsiCompact = 4U;

/** Private sentinel for a node with no parent, child or sibling. */
inline constexpr std::uint32_t GValueNoIndex = UINT32_MAX;

/** Private destination type-node record emitted for a converted property tag. */
struct PropertyTypeNode {
    /** Type name reference in the package name table. */
    NameRef name{};
    /** Serialized child count, or the underlying width sentinel for enum children. */
    std::int32_t parameter_count = 0;
};

/** Private converted destination tag fields preserving source slot identity. */
struct ConvertedPropertyTag {
    /** Stored property name. */
    NameRef property_name{};
    /** True when the stored array index is preserved. */
    bool has_array_index = false;
    /** Stored array index. */
    std::int32_t array_index = 0;
    /** True when the stored property GUID is preserved. */
    bool has_property_guid = false;
    /** Stored property GUID bytes. */
    std::uint8_t property_guid[16] = {};
    /** Modern complete type-tree nodes (empty for legacy tags). */
    std::vector<PropertyTypeNode> type_nodes;
    /** Legacy destination type name (unset for modern tags). */
    NameRef legacy_type{};
    /** True when a legacy enum name is emitted. */
    bool has_legacy_enum_name = false;
    /** Legacy enum type name. */
    NameRef legacy_enum_name{};
};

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

/** Internal decoded value node; mirrors the public uasset_value_node_info record. */
struct DecodedValueNode {
    std::uint32_t kind = 0;
    std::uint32_t role = 0;
    std::uint32_t flags = 0;
    std::uint32_t parent_index = GValueNoIndex;
    std::uint32_t first_child = GValueNoIndex;
    std::uint32_t next_sibling = GValueNoIndex;
    std::uint32_t child_count = 0;
    /** Internal tail of the sibling chain; not exposed through the C ABI. */
    std::uint32_t last_child = GValueNoIndex;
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
    NumericValue numeric{};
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
 * unsupported values become a single GValueKindUnknown root preserving bytes.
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
ValueResult<DecodedPropertyValue> decode_tagged_property_value_with_resolver(
    const Package& package, const TaggedPropertyTag& tag, std::span<const std::uint8_t> value_bytes,
    const ParseLimits& limits, const EnumSchemaResolver& resolver);

} // namespace libuasset
