// SPDX-License-Identifier: MPL-2.0

#include "schema/schema_match_service.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "schema/schema_array_match.h"
#include "schema/schema_match_struct_map.h"

namespace libuasset::schema_match_detail {
namespace {

constexpr const char* GSection = "schema-match";
constexpr std::uint32_t GNoNode = GSchemaNoIndex;
constexpr std::size_t GMaxTypeTreeDepth = 64U;
constexpr std::size_t GMaxStructTypeChildren = 2U;

/** Returns direct child schema field node indices for one field node. */
std::vector<std::uint32_t> schema_children(const schema_detail::SchemaNodeView& schema,
                                           std::uint32_t node_index) {
    std::vector<std::uint32_t> children;
    if (node_index >= schema.nodes.size()) {
        return children;
    }
    const SchemaNodeDescriptor& info = schema.nodes[node_index].info;
    std::uint32_t child = info.first_child;
    while (child != GNoNode && child < schema.nodes.size()) {
        if (schema.nodes[child].info.kind == GSchemaKindField) {
            children.push_back(child);
        }
        child = schema.nodes[child].info.next_sibling;
    }
    return children;
}

/** Returns the serialized root type FName reference of a tag. */
NameRef root_type_ref(const TaggedPropertyTag& tag) noexcept {
    if (tag.modern && !tag.type_tree.empty()) {
        return tag.type_tree.front().name;
    }
    return tag.legacy_type;
}

/** True for schema property kinds valid as EnumProperty underlying numeric leaf. */
bool is_enum_underlying_kind(std::uint32_t kind) noexcept {
    switch (kind) {
    case GSchemaPropertyByte:
    case GSchemaPropertyInt8:
    case GSchemaPropertyInt16:
    case GSchemaPropertyInt32:
    case GSchemaPropertyInt64:
    case GSchemaPropertyUInt16:
    case GSchemaPropertyUInt32:
    case GSchemaPropertyUInt64:
        return true;
    default:
        return false;
    }
}

/** Splits the leading path slice into non-empty '/', '.', ':' separated components. */
std::vector<std::string> split_path_components(const std::string& path, std::size_t end) {
    std::vector<std::string> result;
    std::string current;
    const std::size_t limit = end < path.size() ? end : path.size();
    for (std::size_t index = 0U; index < limit; ++index) {
        const char byte = path[index];
        if (byte == '/' || byte == '.' || byte == ':') {
            if (!current.empty()) {
                result.push_back(std::move(current));
                current.clear();
            }
        } else {
            current.push_back(byte);
        }
    }
    if (!current.empty()) {
        result.push_back(std::move(current));
    }
    return result;
}

/** Collects stored type-tree path outer names depth-first in serialized order. */
bool collect_type_path_outer_names(const Package& package, const TypeNameNode& node,
                                   std::vector<std::string>& out) {
    for (const TypeNameNode& child : node.children) {
        const std::string text =
            child.name_text.empty() ? resolve_name_text(package, child.name) : child.name_text;
        if (text.empty()) {
            return false;
        }
        out.push_back(text);
        if (!collect_type_path_outer_names(package, child, out)) {
            return false;
        }
    }
    return true;
}

/** Compares one stored type-tree path leaf and optional outer names with expected path text. */
bool type_path_matches_expected(const Package& package, const TypeNameNode& stored_path,
                                const std::string& expected_path, const std::string& expected_leaf,
                                bool require_outer) {
    const std::string stored_leaf = stored_path.name_text.empty()
                                        ? resolve_name_text(package, stored_path.name)
                                        : stored_path.name_text;
    if (stored_leaf.empty() || !object_paths_equal(stored_leaf, expected_leaf)) {
        return false;
    }
    std::vector<std::string> stored_outer;
    if (!collect_type_path_outer_names(package, stored_path, stored_outer)) {
        return false;
    }
    const std::size_t separator = expected_path.find_last_of(".:");
    const std::vector<std::string> expected_components =
        split_path_components(expected_path, separator == std::string::npos ? 0U : separator);
    if (expected_components.empty()) {
        return !require_outer || stored_outer.empty();
    }
    if (stored_outer.empty()) {
        return !require_outer;
    }
    if (stored_outer.size() > expected_components.size()) {
        return false;
    }
    const std::size_t offset = expected_components.size() - stored_outer.size();
    for (std::size_t index = 0U; index < stored_outer.size(); ++index) {
        if (!object_paths_equal(stored_outer[index], expected_components[offset + index])) {
            return false;
        }
    }
    return true;
}

/** Matches one stored enum type-path node against a schema enum object reference. */
bool enum_path_identity_matches(const Package& schema_package, const Package& payload_package,
                                const SchemaNodeRecord& record, const TypeNameNode& stored_path) {
    if (!record.info.has_object_ref || record.info.object_ref == 0) {
        return false;
    }
    const ValueResult<std::string> expected_path =
        resolve_object_path(schema_package, record.info.object_ref, {});
    if (!expected_path || expected_path->empty()) {
        return false;
    }
    const std::size_t separator = expected_path->find_last_of(".:");
    const std::string expected_leaf =
        separator == std::string::npos ? *expected_path : expected_path->substr(separator + 1U);
    if (expected_leaf.empty()) {
        return false;
    }
    return type_path_matches_expected(payload_package, stored_path, *expected_path, expected_leaf,
                                      true);
}

/** Matches one modern nested or root StructProperty type node. */
bool struct_node_matches(const Package& schema_package, const Package& payload_package,
                         const schema_detail::SchemaNodeView& schema, std::uint32_t node_index,
                         const TypeNameNode& tag_node, const StructMapIndex& struct_map,
                         std::uint32_t& out_mapping_flags) {
    if (tag_node.children.empty() || tag_node.children.size() > GMaxStructTypeChildren) {
        return false;
    }
    const StoredStructIdentity stored =
        extract_struct_identity_from_node(payload_package, tag_node);
    if (!stored.present) {
        return false;
    }
    const ExpectedStructIdentity expected =
        expected_struct_identity(schema_package, schema.nodes, node_index);
    if (!expected.present) {
        return false;
    }
    if (type_path_matches_expected(payload_package, tag_node.children[0], expected.path,
                                   expected.leaf, false)) {
        return true;
    }
    const std::uint32_t mapping = struct_map.mapping_flags(stored, expected);
    out_mapping_flags |= mapping;
    return mapping != 0U;
}

/** Matches a legacy StructProperty tag against a schema StructProperty node. */
bool legacy_struct_matches(const Package& schema_package,
                           const schema_detail::SchemaNodeView& schema, std::uint32_t node_index,
                           const StoredStructIdentity& stored, const StructMapIndex& struct_map,
                           std::uint32_t& out_mapping_flags) {
    if (!stored.present) {
        return false;
    }
    const ExpectedStructIdentity expected =
        expected_struct_identity(schema_package, schema.nodes, node_index);
    if (!expected.present) {
        return false;
    }
    if (object_paths_equal(expected.leaf, stored.leaf)) {
        return true;
    }
    const std::uint32_t mapping = struct_map.mapping_flags(stored, expected);
    out_mapping_flags |= mapping;
    return mapping != 0U;
}

/** Strictly compares a schema node and modern complete type-tree node recursively. */
bool compare_modern_type_node(const Package& payload_package,
                              const std::vector<const Package*>* schema_packages,
                              const Package& default_schema_package,
                              const schema_detail::SchemaNodeView& schema, std::uint32_t node_index,
                              const TypeNameNode& tag_node, const StructMapIndex& struct_map,
                              std::uint32_t& out_mapping_flags, std::size_t depth) {
    const std::size_t max_depth =
        bounded_limit(effective_max_nesting_depth(payload_package.limits), GMaxTypeTreeDepth);
    if (depth > max_depth || node_index >= schema.nodes.size()) {
        return false;
    }
    const Package& schema_package =
        schema_detail::schema_package_for_node(schema_packages, node_index, default_schema_package);
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const std::string expected = resolve_name_text(schema_package, record.info.type_name);
    const std::string stored = tag_node.name_text.empty()
                                   ? resolve_name_text(payload_package, tag_node.name)
                                   : tag_node.name_text;
    if (expected.empty() || !object_paths_equal(expected, stored)) {
        return false;
    }
    const std::uint32_t kind = record.info.property_kind;
    const std::vector<std::uint32_t> children = schema_children(schema, node_index);
    if (kind == GSchemaPropertyStruct) {
        if (!children.empty()) {
            return false;
        }
        return struct_node_matches(schema_package, payload_package, schema, node_index, tag_node,
                                   struct_map, out_mapping_flags);
    }
    if (kind == GSchemaPropertyEnum) {
        if (children.size() != 1U || tag_node.children.size() != 2U) {
            return false;
        }
        if (!enum_path_identity_matches(schema_package, payload_package, record,
                                        tag_node.children[0])) {
            return false;
        }
        const SchemaNodeRecord& underlying = schema.nodes[children[0]];
        if (!is_enum_underlying_kind(underlying.info.property_kind) ||
            !schema_children(schema, children[0]).empty()) {
            return false;
        }
        return compare_modern_type_node(payload_package, schema_packages, default_schema_package,
                                        schema, children[0], tag_node.children[1], struct_map,
                                        out_mapping_flags, depth + 1U);
    }
    if (kind == GSchemaPropertyByte) {
        if (!children.empty()) {
            return false;
        }
        const bool expected_enum = record.info.has_object_ref && record.info.object_ref != 0;
        if (!expected_enum) {
            return tag_node.children.empty();
        }
        if (tag_node.children.size() != 1U) {
            return false;
        }
        return enum_path_identity_matches(schema_package, payload_package, record,
                                          tag_node.children[0]);
    }
    if (kind == GSchemaPropertyArray || kind == GSchemaPropertySet ||
        kind == GSchemaPropertyOptional || kind == GSchemaPropertyVerseString) {
        if (children.size() != 1U || tag_node.children.size() != 1U) {
            return false;
        }
        return compare_modern_type_node(payload_package, schema_packages, default_schema_package,
                                        schema, children[0], tag_node.children[0], struct_map,
                                        out_mapping_flags, depth + 1U);
    }
    if (kind == GSchemaPropertyMap) {
        if (children.size() != 2U || tag_node.children.size() != 2U) {
            return false;
        }
        return compare_modern_type_node(payload_package, schema_packages, default_schema_package,
                                        schema, children[0], tag_node.children[0], struct_map,
                                        out_mapping_flags, depth + 1U) &&
               compare_modern_type_node(payload_package, schema_packages, default_schema_package,
                                        schema, children[1], tag_node.children[1], struct_map,
                                        out_mapping_flags, depth + 1U);
    }
    if (children.size() != tag_node.children.size()) {
        return false;
    }
    for (std::size_t index = 0U; index < children.size(); ++index) {
        if (!compare_modern_type_node(payload_package, schema_packages, default_schema_package,
                                      schema, children[index], tag_node.children[index], struct_map,
                                      out_mapping_flags, depth + 1U)) {
            return false;
        }
    }
    return true;
}

/** Compares schema children with legacy shallow tag type information. */
bool legacy_type_tree_matches(const Package& payload_package,
                              const std::vector<const Package*>* schema_packages,
                              const Package& default_schema_package,
                              const schema_detail::SchemaNodeView& schema, std::uint32_t node_index,
                              const TaggedPropertyTag& tag,
                              const StoredStructIdentity& stored_struct,
                              const StructMapIndex& struct_map, std::uint32_t& out_mapping_flags) {
    const Package& schema_package =
        schema_detail::schema_package_for_node(schema_packages, node_index, default_schema_package);
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const std::uint32_t kind = record.info.property_kind;
    const std::vector<std::uint32_t> children = schema_children(schema, node_index);
    if (kind == GSchemaPropertyStruct) {
        if (!children.empty()) {
            return false;
        }
        return legacy_struct_matches(schema_package, schema, node_index, stored_struct, struct_map,
                                     out_mapping_flags);
    }
    if (kind == GSchemaPropertyEnum) {
        if (children.size() != 1U) {
            return false;
        }
        const SchemaNodeRecord& underlying = schema.nodes[children[0]];
        if (!is_enum_underlying_kind(underlying.info.property_kind) ||
            !schema_children(schema, children[0]).empty()) {
            return false;
        }
        if (!tag.has_legacy_enum_name || payload_package.names.is_none(tag.legacy_enum_name) ||
            !record.info.has_object_ref || record.info.object_ref == 0) {
            return false;
        }
        const ValueResult<std::string> expected_path =
            resolve_object_path(schema_package, record.info.object_ref, {});
        if (!expected_path || expected_path->empty()) {
            return false;
        }
        const std::size_t separator = expected_path->find_last_of(".:");
        const std::string expected_leaf =
            separator == std::string::npos ? *expected_path : expected_path->substr(separator + 1U);
        const std::string stored = resolve_name_text(payload_package, tag.legacy_enum_name);
        return !expected_leaf.empty() && !stored.empty() &&
               object_paths_equal(stored, expected_leaf);
    }
    if (kind == GSchemaPropertyByte) {
        if (!children.empty()) {
            return false;
        }
        const bool expected_enum = record.info.has_object_ref && record.info.object_ref != 0;
        const bool stored_enum =
            tag.has_legacy_enum_name && !payload_package.names.is_none(tag.legacy_enum_name);
        if (expected_enum != stored_enum) {
            return false;
        }
        if (!expected_enum) {
            return true;
        }
        const ValueResult<std::string> expected_path =
            resolve_object_path(schema_package, record.info.object_ref, {});
        if (!expected_path || expected_path->empty()) {
            return false;
        }
        const std::size_t separator = expected_path->find_last_of(".:");
        const std::string expected_leaf =
            separator == std::string::npos ? *expected_path : expected_path->substr(separator + 1U);
        const std::string stored = resolve_name_text(payload_package, tag.legacy_enum_name);
        return !expected_leaf.empty() && !stored.empty() &&
               object_paths_equal(stored, expected_leaf);
    }
    if (kind == GSchemaPropertyArray || kind == GSchemaPropertySet ||
        kind == GSchemaPropertyOptional || kind == GSchemaPropertyVerseString) {
        if (children.size() != 1U) {
            return false;
        }
        if (!tag.has_legacy_inner_type) {
            return true;
        }
        const Package& child_schema_package = schema_detail::schema_package_for_node(
            schema_packages, children[0], default_schema_package);
        return object_paths_equal(
            resolve_name_text(child_schema_package, schema.nodes[children[0]].info.type_name),
            resolve_name_text(payload_package, tag.legacy_inner_type));
    }
    if (kind == GSchemaPropertyMap) {
        if (children.size() < 2U) {
            return false;
        }
        if (!tag.has_legacy_inner_type || !tag.has_legacy_value_type) {
            return true;
        }
        const Package& key_package = schema_detail::schema_package_for_node(
            schema_packages, children[0], default_schema_package);
        const Package& value_package = schema_detail::schema_package_for_node(
            schema_packages, children[1], default_schema_package);
        return object_paths_equal(
                   resolve_name_text(key_package, schema.nodes[children[0]].info.type_name),
                   resolve_name_text(payload_package, tag.legacy_inner_type)) &&
               object_paths_equal(
                   resolve_name_text(value_package, schema.nodes[children[1]].info.type_name),
                   resolve_name_text(payload_package, tag.legacy_value_type));
    }
    if (!children.empty()) {
        return false;
    }
    return true;
}

/** Compares schema node parameters with the tag type tree or legacy shallow type info. */
bool type_tree_matches(const Package& payload_package,
                       const std::vector<const Package*>* schema_packages,
                       const Package& default_schema_package,
                       const schema_detail::SchemaNodeView& schema, std::uint32_t node_index,
                       const TaggedPropertyTag& tag, const StoredStructIdentity& stored_struct,
                       const StructMapIndex& struct_map, std::uint32_t& out_mapping_flags) {
    out_mapping_flags = 0U;
    if (!tag.modern) {
        return legacy_type_tree_matches(payload_package, schema_packages, default_schema_package,
                                        schema, node_index, tag, stored_struct, struct_map,
                                        out_mapping_flags);
    }
    if (tag.type_tree.empty()) {
        return false;
    }
    return compare_modern_type_node(payload_package, schema_packages, default_schema_package,
                                    schema, node_index, tag.type_tree.front(), struct_map,
                                    out_mapping_flags, 0U);
}

/** Computes match flags for one tag against one schema field candidate. */
std::uint32_t match_flags(const Package& payload_package,
                          const std::vector<const Package*>* schema_packages,
                          const Package& default_schema_package,
                          const schema_detail::SchemaNodeView& schema, std::uint32_t node_index,
                          const TaggedPropertyTag& tag, const StoredStructIdentity& stored_struct,
                          const StructMapIndex& struct_map, bool& out_name_match,
                          bool& out_array_index_out_of_range) {
    out_array_index_out_of_range = false;
    const Package& schema_package =
        schema_detail::schema_package_for_node(schema_packages, node_index, default_schema_package);
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const NameRef schema_name{record.info.name.index, record.info.name.number};
    out_name_match =
        schema_detail::name_refs_match(schema_package, schema_name, payload_package, tag.name);
    if (!out_name_match) {
        return 0U;
    }
    std::uint32_t flags = GSchemaMatchName;
    const std::string schema_type = resolve_name_text(schema_package, record.info.type_name);
    const std::string tag_type = resolve_name_text(payload_package, root_type_ref(tag));
    if (!schema_type.empty() && object_paths_equal(schema_type, tag_type)) {
        flags |= GSchemaMatchType;
        std::uint32_t mapping_flags = 0U;
        if (type_tree_matches(payload_package, schema_packages, default_schema_package, schema,
                              node_index, tag, stored_struct, struct_map, mapping_flags)) {
            flags |= GSchemaMatchTypeTree | mapping_flags;
        }
    }
    const SchemaArrayIndexMatch array_index =
        match_schema_array_index(record.info.array_dim, tag.has_array_index, tag.array_index);
    flags |= array_index.flags;
    out_array_index_out_of_range = array_index.out_of_range;
    return flags;
}

} // namespace

Status match_schema_properties(const Package& payload_package,
                               const schema_detail::SchemaNodeView& schema,
                               const std::vector<const Package*>* schema_node_packages,
                               const TaggedPropertyStream& stream, const StructMapIndex& struct_map,
                               SchemaPropertyMatchReport& out) {
    out.tags.clear();
    out.omitted.clear();

    std::vector<std::uint32_t> top_level;
    std::uint32_t child = schema.nodes.empty() ? GNoNode : schema.nodes[0].info.first_child;
    while (child != GNoNode && child < schema.nodes.size()) {
        top_level.push_back(child);
        child = schema.nodes[child].info.next_sibling;
    }
    std::vector<bool> matched(top_level.size(), false);
    std::uint32_t ordinal = 0U;
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.terminator) {
            break;
        }
        const StoredStructIdentity stored_struct =
            extract_stored_struct_identity(payload_package, tag);
        if (!struct_map.targets_consistent(stored_struct)) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument,
                           "Struct mappings are ambiguous for one stored identity", GSection));
        }
        if (tag.has_array_index && tag.array_index < 0) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property, "Property ArrayIndex is negative",
                           GSection, tag.tag_offset, "property.array_index", "nonnegative"));
        }
        SchemaPropertyMatchTag match;
        match.tag_ordinal = ordinal++;
        match.schema_node_index = GNoNode;
        match.tag_name = tag.name;
        match.tag_root_type = root_type_ref(tag);
        match.array_index = tag.has_array_index ? tag.array_index : 0;
        match.has_array_index = tag.has_array_index;
        match.has_property_guid = tag.has_property_guid;
        match.skipped_serialize = tag.skipped_serialize;
        if (tag.has_property_guid) {
            match.property_guid = tag.property_guid;
        }
        if (stored_struct.present) {
            match.has_struct_identity = true;
            match.tag_struct_name = stored_struct.name;
        }
        if (stored_struct.has_modern_guid) {
            match.has_struct_guid_name = true;
            match.tag_struct_guid_name = stored_struct.modern_guid_name;
        }
        if (stored_struct.has_legacy_guid) {
            match.has_legacy_struct_guid = true;
            std::memcpy(match.legacy_struct_guid, stored_struct.legacy_guid,
                        sizeof(match.legacy_struct_guid));
        }
        std::uint32_t best_node = GNoNode;
        std::uint32_t best_flags = 0U;
        std::size_t best_slot = 0U;
        std::size_t best_score = 0U;
        for (std::size_t slot = 0U; slot < top_level.size(); ++slot) {
            const std::uint32_t node_index = top_level[slot];
            bool name_match = false;
            bool array_index_out_of_range = false;
            const std::uint32_t flags = match_flags(
                payload_package, schema_node_packages, payload_package, schema, node_index, tag,
                stored_struct, struct_map, name_match, array_index_out_of_range);
            if (!name_match) {
                continue;
            }
            if (array_index_out_of_range) {
                return std::unexpected(
                    schema_array_index_error(tag, schema.nodes[node_index].info.array_dim));
            }
            std::size_t score = 0U;
            if ((flags & GSchemaMatchName) != 0U) {
                score += 1U;
            }
            if ((flags & GSchemaMatchType) != 0U) {
                score += 2U;
            }
            if ((flags & GSchemaMatchArrayIndex) != 0U) {
                score += 4U;
            }
            if ((flags & GSchemaMatchTypeTree) != 0U) {
                score += 8U;
            }
            if (score > best_score) {
                best_score = score;
                best_node = node_index;
                best_flags = flags;
                best_slot = slot;
            }
        }
        if (best_node != GNoNode) {
            const SchemaNodeRecord& resolved = schema.nodes[best_node];
            if (resolved.info.array_dim > 0) {
                const std::int32_t index = tag.has_array_index ? tag.array_index : 0;
                if (index < 0 || index >= resolved.info.array_dim) {
                    return std::unexpected(schema_array_index_error(tag, resolved.info.array_dim));
                }
            }
            match.schema_node_index = best_node;
            match.match_flags = best_flags;
            match.schema_name = resolved.info.name;
            match.is_duplicate = matched[best_slot];
            matched[best_slot] = true;
        }
        match.struct_path = stored_struct.present ? stored_struct.rendered : std::string();
        match.struct_guid_name_text =
            stored_struct.has_modern_guid ? stored_struct.modern_guid : std::string();
        out.tags.push_back(std::move(match));
    }
    for (std::size_t slot = 0U; slot < top_level.size(); ++slot) {
        if (matched[slot]) {
            continue;
        }
        const SchemaNodeRecord& record = schema.nodes[top_level[slot]];
        SchemaPropertyOmitted omitted;
        omitted.schema_node_index = top_level[slot];
        omitted.property_kind = record.info.property_kind;
        omitted.array_dim = record.info.array_dim;
        omitted.name = record.info.name;
        omitted.type_name = record.info.type_name;
        out.omitted.push_back(omitted);
    }
    return {};
}

} // namespace libuasset::schema_match_detail
