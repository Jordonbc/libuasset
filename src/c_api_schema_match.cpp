#include "libuasset/libuasset_schema_match.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "c_api_schema_internal.h"
#include "c_api_tagged_internal.h"
#include "package_tables.h"
#include "schema_match_struct_map.h"

/** Owned schema property match report handle. */
struct lu_schema_match_report {
    std::vector<lu_schema_match_tag_info> tags;
    std::vector<std::string> tag_struct_paths;
    std::vector<std::string> tag_struct_guid_names;
    std::vector<lu_schema_match_omitted_info> omitted;
};

namespace {

constexpr const char* GSection = "schema-match";
constexpr std::uint32_t GNoNode = LU_SCHEMA_NO_INDEX;
constexpr std::uint32_t GMaxStructMapEntries = 4096U;
constexpr std::string_view GStructPropertyName = "StructProperty";

using libuasset::NameRef;
using libuasset::Package;
using libuasset::SchemaNodeRecord;
using libuasset::TaggedPropertyTag;
using libuasset::TypeNameNode;

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::schema_match_detail::copy_guid;
using libuasset::schema_match_detail::ExpectedStructIdentity;
using libuasset::schema_match_detail::expected_struct_identity;
using libuasset::schema_match_detail::extract_stored_struct_identity;
using libuasset::schema_match_detail::resolve_name_text;
using libuasset::schema_match_detail::StoredStructIdentity;
using libuasset::schema_match_detail::StructMapIndex;

NameRef from_public(lu_name_ref reference) noexcept {
    NameRef result;
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

lu_name_ref to_public(const NameRef& reference) noexcept {
    lu_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Returns direct child schema field node indices for one field node. */
std::vector<std::uint32_t> schema_children(const lu_schema_list& schema,
                                           std::uint32_t node_index) {
    std::vector<std::uint32_t> children;
    if (node_index >= schema.nodes.size()) {
        return children;
    }
    const lu_schema_node_info& info = schema.nodes[node_index].info;
    std::uint32_t child = info.first_child;
    while (child != GNoNode && child < schema.nodes.size()) {
        if (schema.nodes[child].info.kind == static_cast<std::uint32_t>(LU_SCHEMA_FIELD)) {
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

/** Matches one StructProperty schema field including explicit rename mappings. */
bool struct_type_tree_matches(const Package& package, const lu_schema_list& schema,
                              std::uint32_t node_index, const StoredStructIdentity& stored,
                              const StructMapIndex& struct_map,
                              std::uint32_t& out_mapping_flags) {
    out_mapping_flags = 0U;
    if (!stored.present) {
        return true;
    }
    const SchemaNodeRecord& record = schema.nodes[node_index];
    if (!record.info.has_object_ref || record.info.object_ref == 0) {
        return true;
    }
    const ExpectedStructIdentity expected = expected_struct_identity(package, schema.nodes, node_index);
    if (!expected.present) {
        return false;
    }
    if (expected.leaf == stored.leaf) {
        return true;
    }
    const std::uint32_t mapping = struct_map.mapping_flags(stored, expected);
    out_mapping_flags = mapping;
    return mapping != 0U;
}

/** Compares schema node children type names with modern tag type tree children. */
bool type_tree_matches(const Package& package, const lu_schema_list& schema,
                       std::uint32_t node_index, const TaggedPropertyTag& tag,
                       const StoredStructIdentity& stored_struct,
                       const StructMapIndex& struct_map, std::uint32_t& out_mapping_flags) {
    out_mapping_flags = 0U;
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const std::uint32_t kind = record.info.property_kind;
    const std::vector<std::uint32_t> children = schema_children(schema, node_index);
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_STRUCT) && children.empty()) {
        return struct_type_tree_matches(package, schema, node_index, stored_struct, struct_map,
                                        out_mapping_flags);
    }
    if (!tag.modern) {
        if (children.empty()) {
            return true;
        }
        if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_MAP) &&
            tag.has_legacy_value_type && children.size() >= 2U) {
            const std::string key = resolve_name_text(
                package, from_public(schema.nodes[children[0]].info.type_name));
            const std::string value = resolve_name_text(
                package, from_public(schema.nodes[children[1]].info.type_name));
            return key == resolve_name_text(package, tag.legacy_inner_type) &&
                   value == resolve_name_text(package, tag.legacy_value_type);
        }
        if ((kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_ARRAY) ||
             kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_SET) ||
             kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_OPTIONAL) ||
             kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_VERSE_STRING)) &&
            tag.has_legacy_inner_type) {
            const std::string inner = resolve_name_text(
                package, from_public(schema.nodes[children[0]].info.type_name));
            return inner == resolve_name_text(package, tag.legacy_inner_type);
        }
        return true;
    }
    const std::vector<TypeNameNode>& tag_children = tag.type_tree.front().children;
    if (children.empty()) {
        return true;
    }
    const auto child_matches = [&](std::uint32_t child_index,
                                   const TypeNameNode& tag_child) -> bool {
        const std::string expected = resolve_name_text(
            package, from_public(schema.nodes[child_index].info.type_name));
        const std::string stored = tag_child.name_text.empty()
                                       ? resolve_name_text(package, tag_child.name)
                                       : tag_child.name_text;
        return expected == stored;
    };
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_MAP)) {
        return children.size() >= 2U && tag_children.size() >= 2U &&
               child_matches(children[0], tag_children[0]) &&
               child_matches(children[1], tag_children[1]);
    }
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_ENUM)) {
        for (const TypeNameNode& tag_child : tag_children) {
            for (std::uint32_t child_index : children) {
                if (child_matches(child_index, tag_child)) {
                    return true;
                }
            }
        }
        return false;
    }
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_ARRAY) ||
        kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_SET) ||
        kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_OPTIONAL) ||
        kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_VERSE_STRING)) {
        return !tag_children.empty() && child_matches(children[0], tag_children[0]);
    }
    return true;
}

/** Computes match flags for one tag against one schema field candidate. */
std::uint32_t match_flags(const Package& package, const lu_schema_list& schema,
                          std::uint32_t node_index, const TaggedPropertyTag& tag,
                          const StoredStructIdentity& stored_struct,
                          const StructMapIndex& struct_map, bool& out_name_match) {
    const SchemaNodeRecord& record = schema.nodes[node_index];
    out_name_match = record.info.name.index == tag.name.index &&
                     record.info.name.number == tag.name.number;
    if (!out_name_match) {
        return 0U;
    }
    std::uint32_t flags = LU_SCHEMA_MATCH_NAME;
    const std::string schema_type = resolve_name_text(package, from_public(record.info.type_name));
    const std::string tag_type = resolve_name_text(package, root_type_ref(tag));
    if (!schema_type.empty() && schema_type == tag_type) {
        flags |= LU_SCHEMA_MATCH_TYPE;
        std::uint32_t mapping_flags = 0U;
        if (type_tree_matches(package, schema, node_index, tag, stored_struct, struct_map,
                              mapping_flags)) {
            flags |= LU_SCHEMA_MATCH_TYPE_TREE | mapping_flags;
        }
    }
    const std::int32_t index = tag.has_array_index ? tag.array_index : 0;
    if (record.info.array_dim > 0 && index >= 0 && index < record.info.array_dim) {
        flags |= LU_SCHEMA_MATCH_ARRAY_INDEX;
    }
    return flags;
}

/** Shared schema matching implementation with optional explicit struct mappings. */
lu_status match_schema_properties_impl(const lu_package* package, const lu_schema_list* schema,
                                       const lu_tagged_stream_range* stream,
                                       const lu_schema_match_struct_map_entry* struct_map,
                                       std::uint32_t struct_map_count,
                                       lu_schema_match_report** out_report,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || schema == nullptr || stream == nullptr ||
                out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, schema, stream and output are required", GSection);
            }
            if (struct_map_count != 0U && struct_map == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Struct map entries are required when count is nonzero",
                                    GSection);
            }
            if (struct_map_count > GMaxStructMapEntries) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Struct map entry count exceeds the supported limit",
                                    GSection);
            }
            StructMapIndex struct_map_index;
            for (std::uint32_t map_index = 0U; map_index < struct_map_count; ++map_index) {
                const lu_schema_match_struct_map_entry& entry = struct_map[map_index];
                if (entry.struct_size != sizeof(entry)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Struct map entry size mismatch", GSection);
                }
                if (entry.kind !=
                        static_cast<std::uint32_t>(LU_SCHEMA_MATCH_STRUCT_MAP_PATH) &&
                    entry.kind !=
                        static_cast<std::uint32_t>(LU_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID) &&
                    entry.kind !=
                        static_cast<std::uint32_t>(LU_SCHEMA_MATCH_STRUCT_MAP_LEGACY_GUID)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Struct map entry kind is invalid", GSection);
                }
                if (entry.expected_path == nullptr || entry.expected_path[0] == '\0') {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Struct map entry expected_path is required", GSection);
                }
                const bool text_kind =
                    entry.kind == static_cast<std::uint32_t>(LU_SCHEMA_MATCH_STRUCT_MAP_PATH) ||
                    entry.kind ==
                        static_cast<std::uint32_t>(LU_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID);
                if (text_kind &&
                    (entry.stored_text == nullptr || entry.stored_text[0] == '\0')) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Struct map entry stored_text is required", GSection);
                }
                if (!text_kind) {
                    bool nonzero = false;
                    for (std::size_t byte = 0U; byte < sizeof(entry.stored_legacy_guid);
                         ++byte) {
                        if (entry.stored_legacy_guid[byte] != 0U) {
                            nonzero = true;
                            break;
                        }
                    }
                    if (!nonzero) {
                        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                            "Struct map legacy GUID must be nonzero", GSection);
                    }
                }
                const std::string_view stored_text =
                    text_kind ? std::string_view(entry.stored_text) : std::string_view();
                if (!struct_map_index.add(entry.kind, stored_text, entry.expected_path,
                                          entry.stored_legacy_guid)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Struct map entries are ambiguous for one selector",
                                        GSection);
                }
            }
            libuasset::ValueResult<ParsedTaggedExport> parsed_export =
                parse_tagged_export(package->package, *stream);
            if (!parsed_export) {
                return set_error(error, parsed_export.error());
            }
            const Package& source = package->package;
            std::vector<std::uint32_t> top_level;
            std::uint32_t child = schema->nodes.empty()
                                      ? GNoNode
                                      : schema->nodes[0].info.first_child;
            while (child != GNoNode && child < schema->nodes.size()) {
                top_level.push_back(child);
                child = schema->nodes[child].info.next_sibling;
            }
            std::unique_ptr<lu_schema_match_report> report =
                std::make_unique<lu_schema_match_report>();
            std::vector<bool> matched(top_level.size(), false);
            std::uint32_t ordinal = 0U;
            for (const TaggedPropertyTag& tag : parsed_export->stream.properties) {
                if (tag.terminator) {
                    break;
                }
                const StoredStructIdentity stored_struct =
                    extract_stored_struct_identity(source, tag);
                if (!struct_map_index.targets_consistent(stored_struct)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Struct mappings are ambiguous for one stored identity",
                                        GSection);
                }
                lu_schema_match_tag_info info{};
                info.struct_size = static_cast<std::uint32_t>(sizeof(info));
                info.tag_ordinal = ordinal++;
                info.schema_node_index = GNoNode;
                info.tag_name = to_public(tag.name);
                info.tag_root_type = to_public(root_type_ref(tag));
                info.array_index = tag.has_array_index ? tag.array_index : 0;
                info.has_array_index = tag.has_array_index ? 1U : 0U;
                info.has_property_guid = tag.has_property_guid ? 1U : 0U;
                info.skipped_serialize = tag.skipped_serialize ? 1U : 0U;
                if (tag.has_property_guid) {
                    copy_guid(tag.property_guid, info.property_guid);
                }
                if (stored_struct.present) {
                    info.has_struct_identity = 1U;
                    info.tag_struct_name = to_public(stored_struct.name);
                }
                if (stored_struct.has_modern_guid) {
                    info.has_struct_guid_name = 1U;
                    info.tag_struct_guid_name = to_public(stored_struct.modern_guid_name);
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
                    const std::uint32_t flags = match_flags(
                        source, *schema, node_index, tag, stored_struct, struct_map_index,
                        name_match);
                    if (!name_match) {
                        continue;
                    }
                    std::size_t score = 0U;
                    if ((flags & LU_SCHEMA_MATCH_NAME) != 0U) {
                        score += 1U;
                    }
                    if ((flags & LU_SCHEMA_MATCH_TYPE) != 0U) {
                        score += 2U;
                    }
                    if ((flags & LU_SCHEMA_MATCH_ARRAY_INDEX) != 0U) {
                        score += 4U;
                    }
                    if ((flags & LU_SCHEMA_MATCH_TYPE_TREE) != 0U) {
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
                    info.schema_node_index = best_node;
                    info.match_flags = best_flags;
                    info.schema_name = schema->nodes[best_node].info.name;
                    info.is_duplicate = matched[best_slot] ? 1U : 0U;
                    matched[best_slot] = true;
                }
                report->tags.push_back(info);
                report->tag_struct_paths.push_back(stored_struct.present
                                                       ? stored_struct.rendered
                                                       : std::string());
                report->tag_struct_guid_names.push_back(
                    stored_struct.has_modern_guid ? stored_struct.modern_guid : std::string());
            }
            for (std::size_t slot = 0U; slot < top_level.size(); ++slot) {
                if (matched[slot]) {
                    continue;
                }
                const SchemaNodeRecord& record = schema->nodes[top_level[slot]];
                lu_schema_match_omitted_info info{};
                info.struct_size = static_cast<std::uint32_t>(sizeof(info));
                info.schema_node_index = top_level[slot];
                info.property_kind = record.info.property_kind;
                info.array_dim = record.info.array_dim;
                info.name = record.info.name;
                info.type_name = record.info.type_name;
                report->omitted.push_back(info);
            }
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected schema matching failure");
}

} // namespace

lu_status lu_package_match_schema_properties(const lu_package* package,
                                             const lu_schema_list* schema,
                                             const lu_tagged_stream_range* stream,
                                             lu_schema_match_report** out_report,
                                             lu_error* error) {
    return match_schema_properties_impl(package, schema, stream, nullptr, 0U, out_report, error);
}

lu_status lu_package_match_schema_properties_with_struct_map(
    const lu_package* package, const lu_schema_list* schema,
    const lu_tagged_stream_range* stream,
    const lu_schema_match_struct_map_entry* struct_map, std::uint32_t struct_map_count,
    lu_schema_match_report** out_report, lu_error* error) {
    return match_schema_properties_impl(package, schema, stream, struct_map, struct_map_count,
                                        out_report, error);
}

uint32_t lu_schema_match_report_tag_count(const lu_schema_match_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->tags.size());
}

lu_status lu_schema_match_report_get_tag(const lu_schema_match_report* report, uint32_t ordinal,
                                         lu_schema_match_tag_info* out, lu_error* error) {
    if (report == nullptr || out == nullptr || ordinal >= report->tags.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid tag match index or output",
                            GSection);
    }
    *out = report->tags[ordinal];
    out->struct_size = sizeof(*out);
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

lu_status lu_schema_match_report_get_tag_struct_path(
    const lu_schema_match_report* report, uint32_t ordinal, lu_string* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Struct path output is required", GSection);
    }
    if (report == nullptr || ordinal >= report->tag_struct_paths.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid report or tag ordinal for struct path", GSection);
    }
    const std::string& path = report->tag_struct_paths[ordinal];
    if (path.empty()) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Tag has no stored struct path", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return make_lu_string(path, out, error); },
        GSection, "Unexpected struct path copy failure");
}

lu_status lu_schema_match_report_get_tag_struct_guid_name(
    const lu_schema_match_report* report, uint32_t ordinal, lu_string* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Struct GUID name output is required", GSection);
    }
    if (report == nullptr || ordinal >= report->tag_struct_guid_names.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid report or tag ordinal for struct GUID name", GSection);
    }
    const std::string& name = report->tag_struct_guid_names[ordinal];
    if (name.empty()) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Tag has no stored modern struct GUID child", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return make_lu_string(name, out, error); },
        GSection, "Unexpected struct GUID name copy failure");
}

uint32_t lu_schema_match_report_omitted_count(const lu_schema_match_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->omitted.size());
}

lu_status lu_schema_match_report_get_omitted(const lu_schema_match_report* report,
                                             uint32_t ordinal,
                                             lu_schema_match_omitted_info* out, lu_error* error) {
    if (report == nullptr || out == nullptr || ordinal >= report->omitted.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid omitted property index or output", GSection);
    }
    *out = report->omitted[ordinal];
    out->struct_size = sizeof(*out);
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

void lu_schema_match_report_release(lu_schema_match_report* report) { delete report; }
