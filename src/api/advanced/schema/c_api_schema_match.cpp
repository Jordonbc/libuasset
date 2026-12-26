#include <libuasset/advanced/schema/schema_match.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "schema/schema_array_match.h"
#include "schema/schema_match_struct_map.h"

/** Owned schema property match report handle. */
struct uasset_schema_match_report {
    std::vector<uasset_schema_match_tag_info> tags;
    std::vector<std::string> tag_struct_paths;
    std::vector<std::string> tag_struct_guid_names;
    std::vector<uasset_schema_match_omitted_info> omitted;
};

namespace {
constexpr const char* GSection = "schema-match";
constexpr std::uint32_t GNoNode = UASSET_SCHEMA_NO_INDEX;
constexpr std::size_t GMaxTypeTreeDepth = 64U;
constexpr std::size_t GMaxStructTypeChildren = 2U;

using libuasset::NameRef;
using libuasset::object_paths_equal;
using libuasset::Package;
using libuasset::SchemaNodeRecord;
using libuasset::TaggedPropertyTag;
using libuasset::TypeNameNode;
using libuasset::ValueResult;

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::schema_detail::name_refs_match;
using libuasset::schema_detail::schema_package_for_node;
using libuasset::schema_detail::SchemaNodeView;
using libuasset::schema_match_detail::copy_guid;
using libuasset::schema_match_detail::expected_struct_identity;
using libuasset::schema_match_detail::ExpectedStructIdentity;
using libuasset::schema_match_detail::extract_stored_struct_identity;
using libuasset::schema_match_detail::extract_struct_identity_from_node;
using libuasset::schema_match_detail::resolve_name_text;
using libuasset::schema_match_detail::StoredStructIdentity;
using libuasset::schema_match_detail::StructMapIndex;

/** Converts one internal name reference to the public C ABI representation. */
uasset_name_ref schema_match_to_public(const NameRef& reference) noexcept {
    uasset_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Returns direct child schema field node indices for one field node. */
std::vector<std::uint32_t> schema_children(const SchemaNodeView& schema, std::uint32_t node_index) {
    std::vector<std::uint32_t> children;
    if (node_index >= schema.nodes.size()) {
        return children;
    }
    const libuasset::SchemaNodeDescriptor& info = schema.nodes[node_index].info;
    std::uint32_t child = info.first_child;
    while (child != GNoNode && child < schema.nodes.size()) {
        if (schema.nodes[child].info.kind == libuasset::GSchemaKindField) {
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
    case libuasset::GSchemaPropertyByte:
    case libuasset::GSchemaPropertyInt8:
    case libuasset::GSchemaPropertyInt16:
    case libuasset::GSchemaPropertyInt32:
    case libuasset::GSchemaPropertyInt64:
    case libuasset::GSchemaPropertyUInt16:
    case libuasset::GSchemaPropertyUInt32:
    case libuasset::GSchemaPropertyUInt64:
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
                         const SchemaNodeView& schema, std::uint32_t node_index,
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
bool legacy_struct_matches(const Package& schema_package, const SchemaNodeView& schema,
                           std::uint32_t node_index, const StoredStructIdentity& stored,
                           const StructMapIndex& struct_map, std::uint32_t& out_mapping_flags) {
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
                              const Package& default_schema_package, const SchemaNodeView& schema,
                              std::uint32_t node_index, const TypeNameNode& tag_node,
                              const StructMapIndex& struct_map, std::uint32_t& out_mapping_flags,
                              std::size_t depth) {
    const std::size_t max_depth = libuasset::bounded_limit(
        libuasset::effective_max_nesting_depth(payload_package.limits), GMaxTypeTreeDepth);
    if (depth > max_depth || node_index >= schema.nodes.size()) {
        return false;
    }
    const Package& schema_package =
        schema_package_for_node(schema_packages, node_index, default_schema_package);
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
    if (kind == libuasset::GSchemaPropertyStruct) {
        if (!children.empty()) {
            return false;
        }
        return struct_node_matches(schema_package, payload_package, schema, node_index, tag_node,
                                   struct_map, out_mapping_flags);
    }
    if (kind == libuasset::GSchemaPropertyEnum) {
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
    if (kind == libuasset::GSchemaPropertyByte) {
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
    if (kind == libuasset::GSchemaPropertyArray || kind == libuasset::GSchemaPropertySet ||
        kind == libuasset::GSchemaPropertyOptional ||
        kind == libuasset::GSchemaPropertyVerseString) {
        if (children.size() != 1U || tag_node.children.size() != 1U) {
            return false;
        }
        return compare_modern_type_node(payload_package, schema_packages, default_schema_package,
                                        schema, children[0], tag_node.children[0], struct_map,
                                        out_mapping_flags, depth + 1U);
    }
    if (kind == libuasset::GSchemaPropertyMap) {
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
                              const Package& default_schema_package, const SchemaNodeView& schema,
                              std::uint32_t node_index, const TaggedPropertyTag& tag,
                              const StoredStructIdentity& stored_struct,
                              const StructMapIndex& struct_map, std::uint32_t& out_mapping_flags) {
    const Package& schema_package =
        schema_package_for_node(schema_packages, node_index, default_schema_package);
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const std::uint32_t kind = record.info.property_kind;
    const std::vector<std::uint32_t> children = schema_children(schema, node_index);
    if (kind == libuasset::GSchemaPropertyStruct) {
        if (!children.empty()) {
            return false;
        }
        return legacy_struct_matches(schema_package, schema, node_index, stored_struct, struct_map,
                                     out_mapping_flags);
    }
    if (kind == libuasset::GSchemaPropertyEnum) {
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
    if (kind == libuasset::GSchemaPropertyByte) {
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
    if (kind == libuasset::GSchemaPropertyArray || kind == libuasset::GSchemaPropertySet ||
        kind == libuasset::GSchemaPropertyOptional ||
        kind == libuasset::GSchemaPropertyVerseString) {
        if (children.size() != 1U) {
            return false;
        }
        if (!tag.has_legacy_inner_type) {
            return true;
        }
        const Package& child_schema_package =
            schema_package_for_node(schema_packages, children[0], default_schema_package);
        return object_paths_equal(
            resolve_name_text(child_schema_package, schema.nodes[children[0]].info.type_name),
            resolve_name_text(payload_package, tag.legacy_inner_type));
    }
    if (kind == libuasset::GSchemaPropertyMap) {
        if (children.size() < 2U) {
            return false;
        }
        if (!tag.has_legacy_inner_type || !tag.has_legacy_value_type) {
            return true;
        }
        const Package& key_package =
            schema_package_for_node(schema_packages, children[0], default_schema_package);
        const Package& value_package =
            schema_package_for_node(schema_packages, children[1], default_schema_package);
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
                       const Package& default_schema_package, const SchemaNodeView& schema,
                       std::uint32_t node_index, const TaggedPropertyTag& tag,
                       const StoredStructIdentity& stored_struct, const StructMapIndex& struct_map,
                       std::uint32_t& out_mapping_flags) {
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
                          const Package& default_schema_package, const SchemaNodeView& schema,
                          std::uint32_t node_index, const TaggedPropertyTag& tag,
                          const StoredStructIdentity& stored_struct,
                          const StructMapIndex& struct_map, bool& out_name_match,
                          bool& out_array_index_out_of_range) {
    out_array_index_out_of_range = false;
    const Package& schema_package =
        schema_package_for_node(schema_packages, node_index, default_schema_package);
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const NameRef schema_name{record.info.name.index, record.info.name.number};
    out_name_match = name_refs_match(schema_package, schema_name, payload_package, tag.name);
    if (!out_name_match) {
        return 0U;
    }
    std::uint32_t flags = UASSET_SCHEMA_MATCH_NAME;
    const std::string schema_type = resolve_name_text(schema_package, record.info.type_name);
    const std::string tag_type = resolve_name_text(payload_package, root_type_ref(tag));
    if (!schema_type.empty() && object_paths_equal(schema_type, tag_type)) {
        flags |= UASSET_SCHEMA_MATCH_TYPE;
        std::uint32_t mapping_flags = 0U;
        if (type_tree_matches(payload_package, schema_packages, default_schema_package, schema,
                              node_index, tag, stored_struct, struct_map, mapping_flags)) {
            flags |= UASSET_SCHEMA_MATCH_TYPE_TREE | mapping_flags;
        }
    }
    const libuasset::SchemaArrayIndexMatch array_index = libuasset::match_schema_array_index(
        record.info.array_dim, tag.has_array_index, tag.array_index);
    flags |= array_index.flags;
    out_array_index_out_of_range = array_index.out_of_range;
    return flags;
}

/** Shared schema matching implementation with optional explicit struct mappings. */
uasset_status match_schema_properties_impl(
    const uasset_package* package, const SchemaNodeView* schema,
    const std::vector<const Package*>* schema_packages, const uasset_tagged_stream_range* stream,
    const uasset_schema_match_struct_map_entry* struct_map, std::uint32_t struct_map_count,
    uasset_schema_match_report** out_report, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || schema == nullptr || stream == nullptr ||
                out_report == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, schema, stream and output are required", GSection);
            }
            StructMapIndex struct_map_index;
            std::vector<libuasset::schema_match_detail::StructMapEntry> converted_map;
            const libuasset::schema_match_detail::StructMapEntry* converted_entries = nullptr;
            if (struct_map != nullptr && struct_map_count != 0U) {
                converted_map.reserve(struct_map_count);
                for (std::uint32_t index = 0U; index < struct_map_count; ++index) {
                    const uasset_schema_match_struct_map_entry& source = struct_map[index];
                    libuasset::schema_match_detail::StructMapEntry entry{};
                    entry.struct_size = source.struct_size;
                    entry.kind = source.kind;
                    entry.stored_text = source.stored_text;
                    entry.expected_path = source.expected_path;
                    std::memcpy(entry.stored_legacy_guid, source.stored_legacy_guid,
                                sizeof(entry.stored_legacy_guid));
                    std::memcpy(entry.reserved, source.reserved, sizeof(entry.reserved));
                    entry.expected_modern_guid = source.expected_modern_guid;
                    std::memcpy(entry.expected_legacy_guid, source.expected_legacy_guid,
                                sizeof(entry.expected_legacy_guid));
                    converted_map.push_back(entry);
                }
                converted_entries = converted_map.data();
            }
            const libuasset::Status mapped = libuasset::schema_match_detail::build_struct_map_index(
                converted_entries, struct_map_count, package->package.limits, struct_map_index);
            if (!mapped) {
                return set_error(error, mapped.error());
            }
            libuasset::ValueResult<ParsedTaggedExport> parsed_export =
                parse_tagged_export(package->package, *stream);
            if (!parsed_export) {
                return set_error(error, parsed_export.error());
            }
            const Package& source = package->package;
            std::vector<std::uint32_t> top_level;
            std::uint32_t child =
                schema->nodes.empty() ? GNoNode : schema->nodes[0].info.first_child;
            while (child != GNoNode && child < schema->nodes.size()) {
                top_level.push_back(child);
                child = schema->nodes[child].info.next_sibling;
            }
            std::unique_ptr<uasset_schema_match_report> report =
                std::make_unique<uasset_schema_match_report>();
            std::vector<bool> matched(top_level.size(), false);
            std::uint32_t ordinal = 0U;
            for (const TaggedPropertyTag& tag : parsed_export->stream.properties) {
                if (tag.terminator) {
                    break;
                }
                const StoredStructIdentity stored_struct =
                    extract_stored_struct_identity(source, tag);
                if (!struct_map_index.targets_consistent(stored_struct)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Struct mappings are ambiguous for one stored identity",
                                        GSection);
                }
                uasset_schema_match_tag_info info{};
                info.struct_size = static_cast<std::uint32_t>(sizeof(info));
                info.tag_ordinal = ordinal++;
                info.schema_node_index = GNoNode;
                info.tag_name = schema_match_to_public(tag.name);
                info.tag_root_type = schema_match_to_public(root_type_ref(tag));
                info.array_index = tag.has_array_index ? tag.array_index : 0;
                info.has_array_index = tag.has_array_index ? 1U : 0U;
                if (tag.has_array_index && tag.array_index < 0) {
                    return set_error(
                        error, libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                     "Property ArrayIndex is negative", GSection,
                                                     tag.tag_offset, "property.array_index",
                                                     "nonnegative"));
                }
                info.has_property_guid = tag.has_property_guid ? 1U : 0U;
                info.skipped_serialize = tag.skipped_serialize ? 1U : 0U;
                if (tag.has_property_guid) {
                    copy_guid(tag.property_guid, info.property_guid);
                }
                if (stored_struct.present) {
                    info.has_struct_identity = 1U;
                    info.tag_struct_name = schema_match_to_public(stored_struct.name);
                }
                if (stored_struct.has_modern_guid) {
                    info.has_struct_guid_name = 1U;
                    info.tag_struct_guid_name =
                        schema_match_to_public(stored_struct.modern_guid_name);
                }
                if (stored_struct.has_legacy_guid) {
                    info.has_legacy_struct_guid = 1U;
                    std::memcpy(info.tag_legacy_struct_guid, stored_struct.legacy_guid,
                                sizeof(info.tag_legacy_struct_guid));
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
                        source, schema_packages, source, *schema, node_index, tag, stored_struct,
                        struct_map_index, name_match, array_index_out_of_range);
                    if (!name_match) {
                        continue;
                    }
                    if (array_index_out_of_range) {
                        return set_error(error, libuasset::schema_array_index_error(
                                                    tag, schema->nodes[node_index].info.array_dim));
                    }
                    std::size_t score = 0U;
                    if ((flags & UASSET_SCHEMA_MATCH_NAME) != 0U) {
                        score += 1U;
                    }
                    if ((flags & UASSET_SCHEMA_MATCH_TYPE) != 0U) {
                        score += 2U;
                    }
                    if ((flags & UASSET_SCHEMA_MATCH_ARRAY_INDEX) != 0U) {
                        score += 4U;
                    }
                    if ((flags & UASSET_SCHEMA_MATCH_TYPE_TREE) != 0U) {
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
                    const SchemaNodeRecord& resolved = schema->nodes[best_node];
                    if (resolved.info.array_dim > 0) {
                        const std::int32_t index = tag.has_array_index ? tag.array_index : 0;
                        if (index < 0 || index >= resolved.info.array_dim) {
                            return set_error(error, libuasset::schema_array_index_error(
                                                        tag, resolved.info.array_dim));
                        }
                    }
                    info.schema_node_index = best_node;
                    info.match_flags = best_flags;
                    info.schema_name = schema_match_to_public(resolved.info.name);
                    info.is_duplicate = matched[best_slot] ? 1U : 0U;
                    matched[best_slot] = true;
                }
                report->tags.push_back(info);
                report->tag_struct_paths.push_back(stored_struct.present ? stored_struct.rendered
                                                                         : std::string());
                report->tag_struct_guid_names.push_back(
                    stored_struct.has_modern_guid ? stored_struct.modern_guid : std::string());
            }
            for (std::size_t slot = 0U; slot < top_level.size(); ++slot) {
                if (matched[slot]) {
                    continue;
                }
                const SchemaNodeRecord& record = schema->nodes[top_level[slot]];
                uasset_schema_match_omitted_info info{};
                info.struct_size = static_cast<std::uint32_t>(sizeof(info));
                info.schema_node_index = top_level[slot];
                info.property_kind = record.info.property_kind;
                info.array_dim = record.info.array_dim;
                info.name = schema_match_to_public(record.info.name);
                info.type_name = schema_match_to_public(record.info.type_name);
                report->omitted.push_back(info);
            }
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected schema matching failure");
}

} // namespace

namespace libuasset::c_api_detail {

uasset_status match_schema_properties_with_schema_packages(
    const uasset_package* package, const schema_detail::SchemaNodeView& schema,
    const std::vector<const libuasset::Package*>* schema_node_packages,
    const uasset_tagged_stream_range* stream,
    const uasset_schema_match_struct_map_entry* struct_map, std::uint32_t struct_map_count,
    uasset_schema_match_report** out_report, uasset_error* error) {
    return match_schema_properties_impl(package, &schema, schema_node_packages, stream, struct_map,
                                        struct_map_count, out_report, error);
}

} // namespace libuasset::c_api_detail

uasset_status uasset_package_match_schema_properties(const uasset_package* package,
                                                     const uasset_schema_list* schema,
                                                     const uasset_tagged_stream_range* stream,
                                                     uasset_schema_match_report** out_report,
                                                     uasset_error* error) {
    const SchemaNodeView view{schema == nullptr ? std::span<const SchemaNodeRecord>{}
                                                : std::span<const SchemaNodeRecord>(schema->nodes)};
    return match_schema_properties_impl(package, schema == nullptr ? nullptr : &view, nullptr,
                                        stream, nullptr, 0U, out_report, error);
}

uasset_status uasset_package_match_schema_properties_with_struct_map(
    const uasset_package* package, const uasset_schema_list* schema,
    const uasset_tagged_stream_range* stream,
    const uasset_schema_match_struct_map_entry* struct_map, std::uint32_t struct_map_count,
    uasset_schema_match_report** out_report, uasset_error* error) {
    const SchemaNodeView view{schema == nullptr ? std::span<const SchemaNodeRecord>{}
                                                : std::span<const SchemaNodeRecord>(schema->nodes)};
    return match_schema_properties_impl(package, schema == nullptr ? nullptr : &view, nullptr,
                                        stream, struct_map, struct_map_count, out_report, error);
}

uint32_t uasset_schema_match_report_tag_count(const uasset_schema_match_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->tags.size());
}

uasset_status uasset_schema_match_report_get_tag(const uasset_schema_match_report* report,
                                                 uint32_t ordinal,
                                                 uasset_schema_match_tag_info* out,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr || ordinal >= report->tags.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid tag match index or output", GSection);
            }
            *out = report->tags[ordinal];
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected tag match read failure");
}

uasset_status
uasset_schema_match_report_get_tag_struct_path(const uasset_schema_match_report* report,
                                               uint32_t ordinal, uasset_string* out,
                                               uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Struct path output is required",
                            GSection);
    }
    if (report == nullptr || ordinal >= report->tag_struct_paths.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid report or tag ordinal for struct path", GSection);
    }
    const std::string& path = report->tag_struct_paths[ordinal];
    if (path.empty()) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tag has no stored struct path", GSection);
    }
    return guard_tagged_operation(
        error, [&]() -> uasset_status { return make_uasset_string(path, out, error); }, GSection,
        "Unexpected struct path copy failure");
}

uasset_status
uasset_schema_match_report_get_tag_struct_guid_name(const uasset_schema_match_report* report,
                                                    uint32_t ordinal, uasset_string* out,
                                                    uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct GUID name output is required", GSection);
    }
    if (report == nullptr || ordinal >= report->tag_struct_guid_names.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid report or tag ordinal for struct GUID name", GSection);
    }
    const std::string& name = report->tag_struct_guid_names[ordinal];
    if (name.empty()) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tag has no stored modern struct GUID child", GSection);
    }
    return guard_tagged_operation(
        error, [&]() -> uasset_status { return make_uasset_string(name, out, error); }, GSection,
        "Unexpected struct GUID name copy failure");
}

uint32_t uasset_schema_match_report_omitted_count(const uasset_schema_match_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->omitted.size());
}

uasset_status uasset_schema_match_report_get_omitted(const uasset_schema_match_report* report,
                                                     uint32_t ordinal,
                                                     uasset_schema_match_omitted_info* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr || ordinal >= report->omitted.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid omitted property index or output", GSection);
            }
            *out = report->omitted[ordinal];
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected omitted property read failure");
}

void uasset_schema_match_report_release(uasset_schema_match_report* report) {
    delete report;
}
