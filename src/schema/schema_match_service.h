// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "property/properties.h"
#include "schema/schema_match_struct_map.h"
#include "schema/schema_node_view.h"

namespace libuasset::schema_match_detail {

/** Private match flag bits; public ABI parity is asserted at the C adapter. */
inline constexpr std::uint32_t GSchemaMatchName = 1U << 0;
inline constexpr std::uint32_t GSchemaMatchType = 1U << 1;
inline constexpr std::uint32_t GSchemaMatchArrayIndex = 1U << 2;
inline constexpr std::uint32_t GSchemaMatchTypeTree = 1U << 3;

/** One tag's private schema matching result. */
struct SchemaPropertyMatchTag {
    /** Zero-based ordinal of the non-terminating tag in the stream. */
    std::uint32_t tag_ordinal = 0U;
    /** Matching top-level schema node index, or GSchemaNoIndex. */
    std::uint32_t schema_node_index = GSchemaNoIndex;
    /** Private schema match flag bitmask. */
    std::uint32_t match_flags = 0U;
    /** True when an earlier tag already matched the same schema field. */
    bool is_duplicate = false;
    /** Serialized tag name reference. */
    NameRef tag_name{};
    /** Serialized root type name reference. */
    NameRef tag_root_type{};
    /** Schema field name reference when matched; zero otherwise. */
    NameRef schema_name{};
    /** Stored struct name reference for a StructProperty tag when present. */
    NameRef tag_struct_name{};
    /** Stored modern struct type-tree GUID child FName when present. */
    NameRef tag_struct_guid_name{};
    /** Effective static array index (stored value or zero). */
    std::int32_t array_index = 0;
    /** True when the tag carried an ArrayIndex field. */
    bool has_array_index = false;
    /** True when the tag carried a PropertyGuid field. */
    bool has_property_guid = false;
    /** Serialized PropertyGuid when has_property_guid is true. */
    Guid property_guid{};
    /** True when the tag is a SkippedSerialize marker. */
    bool skipped_serialize = false;
    /** True when tag_struct_name holds an original stored struct path name. */
    bool has_struct_identity = false;
    /** True when tag_struct_guid_name holds a stored modern GUID child. */
    bool has_struct_guid_name = false;
    /** True when legacy_struct_guid holds a stored legacy StructGuid. */
    bool has_legacy_struct_guid = false;
    /** Stored legacy StructGuid bytes in A, B, C, D word order. */
    std::uint8_t legacy_struct_guid[16] = {};
    /** Rendered modern stored struct path or legacy StructName text. */
    std::string struct_path;
    /** Stored modern GUID child FName text when present. */
    std::string struct_guid_name_text;
};

/** One top-level schema property with no matching serialized tag. */
struct SchemaPropertyOmitted {
    /** Top-level schema node index. */
    std::uint32_t schema_node_index = 0U;
    /** Private schema property kind. */
    std::uint32_t property_kind = 0U;
    /** Declared static array dimension. */
    std::int32_t array_dim = 0;
    /** Schema field name reference. */
    NameRef name{};
    /** Schema field type name reference. */
    NameRef type_name{};
};

/** Private schema matching result independent of the public C report layout. */
struct SchemaPropertyMatchReport {
    /** One match result per non-terminating stream tag, in stream order. */
    std::vector<SchemaPropertyMatchTag> tags;
    /** Unmatched top-level schema fields, in schema order. */
    std::vector<SchemaPropertyOmitted> omitted;
};

/**
 * Matches parsed tagged properties against one schema node view.
 *
 * @param payload_package Package owning the parsed tag stream and names.
 * @param schema Borrowed decoded schema node view.
 * @param schema_node_packages Optional per-node schema packages; null uses payload_package.
 * @param stream Parsed tagged property stream.
 * @param struct_map Explicit renamed-struct mapping index.
 * @param out Receives tag matches and omitted schema fields on success.
 * @return Success or a structured schema-match failure.
 */
Status match_schema_properties(const Package& payload_package,
                               const schema_detail::SchemaNodeView& schema,
                               const std::vector<const Package*>* schema_node_packages,
                               const TaggedPropertyStream& stream, const StructMapIndex& struct_map,
                               SchemaPropertyMatchReport& out);

} // namespace libuasset::schema_match_detail
