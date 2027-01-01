// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "schema/schema_registry.h"

namespace libuasset {

struct SchemaRegistry;

/** C-neutral private schema node descriptor backing the public C ABI. */
struct SchemaNodeDescriptor {
    /** Size of this descriptor in bytes. */
    std::uint32_t struct_size = 0U;
    /** Node kind. */
    std::uint32_t kind = 0U;
    /** Node role. */
    std::uint32_t role = 0U;
    /** Decoded property kind. */
    std::uint32_t property_kind = 0U;
    /** Parent node index or GSchemaNoIndex for the root. */
    std::uint32_t parent_index = GSchemaNoIndex;
    /** First child node index or GSchemaNoIndex. */
    std::uint32_t first_child = GSchemaNoIndex;
    /** Next sibling node index or GSchemaNoIndex. */
    std::uint32_t next_sibling = GSchemaNoIndex;
    /** Number of direct children. */
    std::uint32_t child_count = 0U;
    /** Number of top-level properties; meaningful for the root node. */
    std::uint32_t property_count = 0U;
    /** Node byte offset relative to the start of the decoded input. */
    std::uint64_t byte_offset = 0U;
    /** Node byte size relative to the start of the decoded input. */
    std::uint64_t byte_size = 0U;
    /** Field type FName for field nodes; zero otherwise. */
    NameRef type_name{};
    /** Field NamePrivate FName or metadata key FName. */
    NameRef name{};
    /** RepNotifyFunc FName for field nodes; zero otherwise. */
    NameRef rep_notify_func{};
    /** FieldPathProperty PropertyClass FName when present. */
    NameRef field_path_property_class{};
    /** Static array dimension count; zero for non-field nodes. */
    std::int32_t array_dim = 0;
    /** Serialized element size; zero for non-field nodes. */
    std::int32_t element_size = 0;
    /** PropertyFlags bitmask. */
    std::uint64_t property_flags = 0U;
    /** FField FlagsPrivateDummy serialized value. */
    std::uint32_t field_flags_dummy = 0U;
    /** DefaultRepIndex compatibility field. */
    std::uint16_t default_rep_index = 0U;
    /** BlueprintReplicationCondition byte. */
    std::uint8_t blueprint_replication_condition = 0U;
    /** Nonzero when the FField metadata presence flag was set. */
    std::uint8_t has_metadata = 0U;
    /** Nonzero when field_path_property_class is populated. */
    std::uint8_t has_field_path_property_class = 0U;
    /** Primary raw package index carried by the field. */
    std::int32_t object_ref = 0;
    /** Nonzero when object_ref is populated. */
    std::uint8_t has_object_ref = 0U;
    /** BoolProperty FieldSize byte when has_bool_layout is set. */
    std::uint8_t bool_field_size = 0U;
    /** BoolProperty ByteOffset byte. */
    std::uint8_t bool_byte_offset = 0U;
    /** BoolProperty ByteMask byte. */
    std::uint8_t bool_byte_mask = 0U;
    /** BoolProperty FieldMask byte. */
    std::uint8_t bool_field_mask = 0U;
    /** BoolProperty BoolSize byte. */
    std::uint8_t bool_bool_size = 0U;
    /** BoolProperty NativeBool byte. */
    std::uint8_t bool_native_bool = 0U;
    /** Nonzero when the six BoolProperty layout bytes are populated. */
    std::uint8_t has_bool_layout = 0U;
    /** VerseClassProperty bRequiresConcrete flag. */
    std::uint8_t verse_requires_concrete = 0U;
    /** VerseClassProperty bRequiresCastable flag. */
    std::uint8_t verse_requires_castable = 0U;
    /** Nonzero when the VerseClassProperty flags are populated. */
    std::uint8_t has_verse_flags = 0U;
    /** Secondary raw package index. */
    std::int32_t secondary_object_ref = 0;
    /** Nonzero when secondary_object_ref is populated. */
    std::uint8_t has_secondary_object_ref = 0U;
    /** Reserved padding; zero. */
    std::uint8_t reserved[3] = {};
};

/** Private property kind id; public ABI parity is tested at the adapter. */
using SchemaPropertyKind = std::uint32_t;

/** Private schema node kind, role and property kind numeric values. */
inline constexpr std::uint32_t GSchemaKindRoot = 0U;
inline constexpr std::uint32_t GSchemaKindField = 1U;
inline constexpr std::uint32_t GSchemaKindMetadata = 2U;
inline constexpr std::uint32_t GSchemaRoleRoot = 0U;
inline constexpr std::uint32_t GSchemaRoleProperty = 1U;
inline constexpr std::uint32_t GSchemaRoleMetadata = 2U;
inline constexpr std::uint32_t GSchemaRoleInner = 3U;
inline constexpr std::uint32_t GSchemaRoleKey = 4U;
inline constexpr std::uint32_t GSchemaRoleValue = 5U;
inline constexpr std::uint32_t GSchemaRoleUnderlying = 6U;
inline constexpr std::uint32_t GSchemaPropertyUnknown = 0U;
inline constexpr std::uint32_t GSchemaPropertyInt8 = 1U;
inline constexpr std::uint32_t GSchemaPropertyInt16 = 2U;
inline constexpr std::uint32_t GSchemaPropertyInt32 = 3U;
inline constexpr std::uint32_t GSchemaPropertyInt64 = 4U;
inline constexpr std::uint32_t GSchemaPropertyUInt16 = 5U;
inline constexpr std::uint32_t GSchemaPropertyUInt32 = 6U;
inline constexpr std::uint32_t GSchemaPropertyUInt64 = 7U;
inline constexpr std::uint32_t GSchemaPropertyFloat = 8U;
inline constexpr std::uint32_t GSchemaPropertyDouble = 9U;
inline constexpr std::uint32_t GSchemaPropertyBool = 10U;
inline constexpr std::uint32_t GSchemaPropertyByte = 11U;
inline constexpr std::uint32_t GSchemaPropertyEnum = 12U;
inline constexpr std::uint32_t GSchemaPropertyName = 13U;
inline constexpr std::uint32_t GSchemaPropertyStr = 14U;
inline constexpr std::uint32_t GSchemaPropertyUtf8Str = 15U;
inline constexpr std::uint32_t GSchemaPropertyAnsiStr = 16U;
inline constexpr std::uint32_t GSchemaPropertyText = 17U;
inline constexpr std::uint32_t GSchemaPropertyObject = 18U;
inline constexpr std::uint32_t GSchemaPropertyWeakObject = 19U;
inline constexpr std::uint32_t GSchemaPropertyLazyObject = 20U;
inline constexpr std::uint32_t GSchemaPropertyInterface = 21U;
inline constexpr std::uint32_t GSchemaPropertyClass = 22U;
inline constexpr std::uint32_t GSchemaPropertySoftObject = 23U;
inline constexpr std::uint32_t GSchemaPropertySoftClass = 24U;
inline constexpr std::uint32_t GSchemaPropertyStruct = 25U;
inline constexpr std::uint32_t GSchemaPropertyArray = 26U;
inline constexpr std::uint32_t GSchemaPropertySet = 27U;
inline constexpr std::uint32_t GSchemaPropertyOptional = 28U;
inline constexpr std::uint32_t GSchemaPropertyMap = 29U;
inline constexpr std::uint32_t GSchemaPropertyDelegate = 30U;
inline constexpr std::uint32_t GSchemaPropertyMulticastInlineDelegate = 31U;
inline constexpr std::uint32_t GSchemaPropertyMulticastSparseDelegate = 32U;
inline constexpr std::uint32_t GSchemaPropertyFieldPath = 33U;
inline constexpr std::uint32_t GSchemaPropertyVerseClass = 34U;
inline constexpr std::uint32_t GSchemaPropertyVerseString = 35U;
inline constexpr std::uint32_t GSchemaPropertyVerseDynamic = 36U;
inline constexpr std::uint32_t GSchemaPropertyVerseCell = 37U;
inline constexpr std::uint32_t GSchemaPropertyVerseValue = 38U;
inline constexpr std::uint32_t GSchemaPropertyVerseRestValue = 39U;

/**
 * One decoded schema node and its optional metadata FString value.
 */
struct SchemaNodeRecord {
    /** Public node descriptor copied by the C ABI. */
    SchemaNodeDescriptor info{};
    /** UTF-8/ANSI metadata value text; empty for non-metadata nodes. */
    std::string metadata_value;
    /** Exact stored FString form when metadata was decoded from wire bytes. */
    FString metadata_wire;
    /** Nonzero when metadata_wire retains the original encoded form. */
    bool has_metadata_wire = false;
    /** Nonzero when the field was decoded as a registered external type. */
    bool external_field = false;
    /** Decoded extras for a registered external field type, in wire order. */
    std::vector<SchemaExtraRecord> external_extras;
    /** True when this node was synthesized from a legacy pre-FProperties UProperty. */
    bool legacy_property = false;
    /** Exact legacy UProperty object class name (for example "UIntProperty"). */
    std::string legacy_class_name;
    /** True when the legacy UProperty UField::Next field was present. */
    bool legacy_has_next = false;
    /** Legacy UProperty UField::Next raw package index. */
    std::int32_t legacy_next = 0;
};

/**
 * Result of decoding one schema property list.
 */
struct ParsedSchemaList {
    /** Depth-first node array starting at the synthetic root. */
    std::vector<SchemaNodeRecord> nodes;
    /** Number of bytes consumed from the start of the input. */
    std::size_t consumed = 0;
};

/**
 * Decodes a UStruct/UClass schema property list with the package wire order.
 *
 * @param package Package supplying byte order, names and table sizes.
 * @param data Serialized schema list bytes.
 * @param editor_metadata True when the editor metadata block is present.
 * @param registry Optional caller-supplied external field descriptors.
 * @return Parsed schema nodes or an Error.
 */
ValueResult<ParsedSchemaList> decode_schema_list(const Package& package,
                                                 std::span<const std::uint8_t> data,
                                                 bool editor_metadata,
                                                 const SchemaRegistry* registry = nullptr);

/** Returns true when a field type name is a built-in core descriptor type. */
bool is_builtin_schema_property_type(std::string_view name) noexcept;

/**
 * Encodes a validated schema node snapshot back to the package schema-list
 * wire format using the package byte order and name/import/export bounds.
 *
 * The snapshot must represent one complete schema list. Metadata FString
 * values preserve their decoded wire encoding when available; external
 * field extras are re-encoded from their captured descriptors. Unknown
 * property kinds, inconsistent child roles, cycles and out-of-range
 * references are rejected without producing partial output.
 *
 * @param package Package supplying byte order, names and table bounds.
 * @param nodes Depth-first schema node records starting at the root.
 * @param editor_metadata Must be true to emit the editor metadata block.
 * @return Encoded bytes or an Error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_schema_list(const Package& package, const std::vector<SchemaNodeRecord>& nodes,
                   bool editor_metadata);

} // namespace libuasset
