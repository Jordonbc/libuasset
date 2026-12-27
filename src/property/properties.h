// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package_tables.h"

namespace libuasset {

/**
 * Node in a modern property tag's recursive type-name tree.
 */
struct TypeNameNode {
    /** Node type name reference. */
    NameRef name;
    /** Number of child type nodes recorded for this node. */
    std::int32_t inner_count = 0;
    /** Child type nodes in serialized order. */
    std::vector<TypeNameNode> children;
    /** Resolved UTF-8 type name text. */
    std::string name_text;
};

/**
 * Parsed property tag from a tagged property stream.
 *
 * Supports both modern UE5 complete-type-name tags and legacy type-name tags;
 * only the fields relevant to the parsed tag generation are populated.
 */
struct TaggedPropertyTag {
    /** True when this entry is the terminating "None" tag. */
    bool terminator = false;
    /** Property name reference. */
    NameRef name;
    /** Resolved UTF-8 property name text. */
    std::string name_text;

    /** True when parsed using modern complete type-name tag encoding. */
    bool modern = false;
    /** Recursive type-name tree (modern encoding). */
    std::vector<TypeNameNode> type_tree;
    /** Root property type name text. */
    std::string root_type_name;

    /** Legacy property type name reference. */
    NameRef legacy_type;
    /** Legacy inner type name (Array/Optional/Set/Map). */
    NameRef legacy_inner_type;
    /** Legacy value type name (Map). */
    NameRef legacy_value_type;
    /** Legacy struct name for StructProperty. */
    NameRef legacy_struct_name;
    /** Legacy enum name for ByteProperty/EnumProperty. */
    NameRef legacy_enum_name;
    /** True when legacy_inner_type is present. */
    bool has_legacy_inner_type = false;
    /** True when legacy_value_type is present. */
    bool has_legacy_value_type = false;
    /** True when legacy_struct_name is present. */
    bool has_legacy_struct_name = false;
    /** True when legacy_enum_name is present. */
    bool has_legacy_enum_name = false;
    /** True when legacy_struct_guid is present. */
    bool has_legacy_struct_guid = false;
    /** Legacy struct GUID when present. */
    Guid legacy_struct_guid;
    /** Legacy inline bool value for BoolProperty. */
    bool legacy_bool_value = false;
    /** True when legacy_bool_value is present. */
    bool has_legacy_bool_value = false;

    /** Serialized value size field in bytes. */
    std::int32_t size = 0;
    /** Offset of the size field from the start of the tag. */
    std::int32_t size_field_offset = 0;
    /** Property tag flags byte. */
    std::uint8_t flags = 0;
    /** True when array_index is present. */
    bool has_array_index = false;
    /** Property array index when present. */
    std::int32_t array_index = 0;
    /** True when property_guid is present. */
    bool has_property_guid = false;
    /** Property GUID when present. */
    Guid property_guid;
    /** True when extension block fields were present in the tag. */
    bool has_extensions = false;
    /** Extension presence bitmask. */
    std::uint8_t extension_mask = 0;
    /** True when overridable information is present. */
    bool has_overridable_information = false;
    /** Overridden property operation value. */
    std::uint8_t overridden_property_operation = 0;
    /** True when experimental overridable logic is enabled. */
    bool experimental_overridable_logic = false;
    /** True when an external objects extension is present. */
    bool has_external_objects = false;
    /** True when the external-objects extension is experimental. */
    bool experimental_external_objects = false;

    /** True when a future encoding flag is present; semantic edits must not interpret it. */
    bool has_unknown_flags = false;
    /** True when the BinaryOrNativeSerialize flag is set. */
    bool has_binary_or_native_serialize = false;
    /** True when the BoolTrue flag/value is set. */
    bool bool_true = false;
    /** Stream-relative location of the inline BoolTrue flag or legacy BoolVal. */
    std::uint64_t bool_wire_offset = 0;
    /** Bit to replace; zero when the tag does not store an inline bool. */
    std::uint8_t bool_wire_mask = 0;
    /** True when the SkipSerialize flag is set. */
    bool skipped_serialize = false;

    /** Absolute offset of the tag within the parsed stream. */
    std::uint64_t tag_offset = 0;
    /** Serialized tag header size in bytes. */
    std::uint64_t tag_size = 0;
    /** Offset of the property value within the parsed stream. */
    std::uint64_t value_offset = 0;
    /** Serialized property value size in bytes. */
    std::uint64_t value_size = 0;
    /** True when a value region follows the tag (false for bool/skipped). */
    bool has_value_bytes = false;
};

/**
 * Parsed tagged property stream, including raw consumed bytes for replacement.
 */
struct TaggedPropertyStream {
    /** True when the stream is byte-swapped. */
    bool byte_swapped = false;
    /** True when a root class-control byte was parsed. */
    bool has_root_class_control = false;
    /** Root class-control mask byte. */
    std::uint8_t root_control_mask = 0;
    /** True when a root overridden operation byte follows the mask. */
    bool root_has_overridden_operation = false;
    /** Root overridden property operation value. */
    std::uint8_t root_overridden_operation = 0;
    /** Parsed tags in stream order, including the terminating entry. */
    std::vector<TaggedPropertyTag> properties;
    /** Offset of the terminating tag within raw, when parsed. */
    std::uint64_t terminator_offset = 0;
    /** Number of bytes consumed from the input by parsing. */
    std::uint64_t consumed_size = 0;
    /** Raw bytes consumed by parsing (the input prefix ending after the terminator). */
    std::vector<std::uint8_t> raw;
};

/**
 * Parses a tagged property stream from bytes.
 *
 * @param bytes Input property stream bytes.
 * @param class_stream True for a class stream (root control handling under UE5).
 * @param versions Version view controlling tag encoding.
 * @param names Name table used to validate name references.
 * @param limits Parsing limits.
 * @param diagnostics Receives non-fatal warnings.
 * @param byte_swapped True for a big-endian tagged stream.
 * @param retain_raw Keep an owned copy of the consumed bytes for raw replacement.
 * @return Parsed stream or malformed_property/malformed_structure Error.
 */
ValueResult<TaggedPropertyStream>
parse_tagged_property_stream(std::span<const std::uint8_t> bytes, bool class_stream,
                             const VersionView& versions, const NameTable& names,
                             const ParseLimits& limits, Diagnostics& diagnostics,
                             bool byte_swapped = false, bool retain_raw = true);

/**
 * Parses one legacy property tag header (including type extras, GUID and
 * extension block) from reader without consuming its value bytes.
 *
 * The reader advances exactly to the first value byte (or stays after the tag
 * for a BoolProperty whose value is stored in the tag). A terminating None tag
 * is rejected because an embedded inner tag is required.
 *
 * @param reader Reader positioned at the start of the inner tag.
 * @param versions Version view controlling the legacy tag layout.
 * @param names Name table used to validate name references.
 * @param limits Parsing limits.
 * @param diagnostics Receives non-fatal warnings.
 * @return Parsed non-terminator tag or malformed_property Error.
 */
ValueResult<TaggedPropertyTag> parse_single_legacy_property_tag(BinaryReader& reader,
                                                                const VersionView& versions,
                                                                const NameTable& names,
                                                                const ParseLimits& limits,
                                                                Diagnostics& diagnostics);

/**
 * Replaces a property value region in a parsed tagged property stream.
 *
 * The tag header is preserved except for the serialized size field, which is
 * updated to new_value.size(). Offsets in the stream must be in range and the
 * selected property must be non-terminator with a value region.
 *
 * @param stream Parsed stream providing raw bytes and tag offsets.
 * @param property_index Index into stream.properties.
 * @param new_value Replacement value bytes.
 * @return Reconstructed stream bytes, or invalid_argument/internal_error Error.
 */
ValueResult<std::vector<std::uint8_t>>
replace_tagged_property_value(const TaggedPropertyStream& stream, std::size_t property_index,
                              std::span<const std::uint8_t> new_value);

} // namespace libuasset
