#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "libuasset/libuasset_property_delta.h"
#include "libuasset/libuasset_schema.h"
#include "package.h"
#include "properties.h"

namespace libuasset::property_delta_detail {

/**
 * Converts a public FName reference into internal form.
 *
 * @param reference Public name reference.
 * @return Equivalent internal name reference.
 */
NameRef from_public(lu_name_ref reference) noexcept;

/**
 * Converts an internal FName reference into public form.
 *
 * @param reference Internal name reference.
 * @return Equivalent public name reference.
 */
lu_name_ref public_name(const NameRef& reference) noexcept;

/**
 * Copies an internal GUID into public little-endian A/B/C/D byte order.
 *
 * @param guid Source GUID.
 * @param out Destination 16-byte array.
 */
void copy_guid(const libuasset::Guid& guid, std::uint8_t (&out)[16]) noexcept;

/**
 * Resolves a name reference to UTF-8 text, returning empty on failure.
 *
 * @param package Package supplying the name table.
 * @param reference Name reference to resolve.
 * @return Resolved text or an empty string.
 */
std::string resolve_text(const Package& package, const NameRef& reference);

/**
 * Returns the root property type name of a parsed tag.
 *
 * @param tag Parsed tagged property.
 * @return Root type name reference.
 */
NameRef tag_root_type(const TaggedPropertyTag& tag) noexcept;

/**
 * Returns direct child schema field node indices of one schema node.
 *
 * @param schema Decoded schema list.
 * @param node_index Parent node index.
 * @return Child schema field indices in sibling order.
 */
std::vector<std::uint32_t> schema_field_children(const lu_schema_list& schema,
                                                 std::uint32_t node_index);

/**
 * Matches one modern tag type-tree node against a schema node tree.
 *
 * @param package Package supplying name resolution.
 * @param schema Decoded schema list.
 * @param node_index Schema node to compare.
 * @param tag_node Tag type-name node.
 * @param depth Current recursion depth.
 * @return True when the type trees match.
 */
bool match_schema_type_node(const Package& package, const lu_schema_list& schema,
                            std::uint32_t node_index, const TypeNameNode& tag_node,
                            std::size_t depth);

/**
 * Matches a parsed tag type tree against a schema field node.
 *
 * @param package Package supplying name resolution.
 * @param schema Decoded schema list.
 * @param node_index Schema field node index.
 * @param tag Parsed tagged property.
 * @return True when the tag type is compatible with the schema field.
 */
bool match_schema_tree(const Package& package, const lu_schema_list& schema,
                       std::uint32_t node_index, const TaggedPropertyTag& tag);

/**
 * Builds the synthetic modern type tree for a schema node default decode.
 *
 * @param package Package supplying name resolution.
 * @param schema Decoded schema list.
 * @param node_index Schema node index.
 * @param depth Current recursion depth.
 * @return Synthetic type-name node.
 */
TypeNameNode schema_type_node(const Package& package, const lu_schema_list& schema,
                              std::uint32_t node_index, std::size_t depth);

/**
 * Decodes caller-supplied exact default bytes into a semantic value snapshot.
 *
 * @param package Package supplying versions, byte order and limits.
 * @param field Delta field record carrying default bytes.
 * @param schema Optional schema list for schema-node defaults.
 * @param schema_node_index Schema node index when has_schema_node is true.
 * @param has_schema_node True when the field identity came from a schema node.
 * @param name Effective field name.
 * @param root_type Effective root property type.
 * @param out_value Receives newly allocated value snapshot on success.
 * @param error Optional error output.
 * @return LU_OK or a structured decoding error.
 */
lu_status decode_default_value(const Package& package, const lu_property_delta_field& field,
                               const lu_schema_list* schema, std::uint32_t schema_node_index,
                               bool has_schema_node, const NameRef& name, const NameRef& root_type,
                               lu_property_value** out_value, lu_error* error);

} // namespace libuasset::property_delta_detail
