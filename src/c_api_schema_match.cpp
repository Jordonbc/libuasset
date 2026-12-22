#include "libuasset/libuasset_schema_match.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "c_api_schema_internal.h"
#include "c_api_tagged_internal.h"
#include "package_tables.h"

/** Owned schema property match report handle. */
struct lu_schema_match_report {
    std::vector<lu_schema_match_tag_info> tags;
    std::vector<lu_schema_match_omitted_info> omitted;
};

namespace {

constexpr const char* GSection = "schema-match";
constexpr std::uint32_t GNoNode = LU_SCHEMA_NO_INDEX;

using libuasset::NameRef;
using libuasset::Package;
using libuasset::SchemaNodeRecord;
using libuasset::TaggedPropertyTag;
using libuasset::TypeNameNode;

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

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

/** Resolves a name reference to text, returning empty on failure. */
std::string resolve_text(const Package& package, const NameRef& reference) {
    const libuasset::ValueResult<std::string> text =
        libuasset::resolve_name_ref(package, reference);
    return text ? *text : std::string();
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

/** Compares schema node children type names with modern tag type tree children. */
bool type_tree_matches(const Package& package, const lu_schema_list& schema,
                       std::uint32_t node_index, const TaggedPropertyTag& tag) {
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const std::uint32_t kind = record.info.property_kind;
    const std::vector<std::uint32_t> children = schema_children(schema, node_index);
    if (!tag.modern) {
        if (children.empty()) {
            return true;
        }
        const std::uint32_t first_kind =
            schema.nodes[children[0]].info.property_kind;
        (void)first_kind;
        if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_MAP) &&
            tag.has_legacy_value_type && children.size() >= 2U) {
            const std::string key = resolve_text(
                package, from_public(schema.nodes[children[0]].info.type_name));
            const std::string value = resolve_text(
                package, from_public(schema.nodes[children[1]].info.type_name));
            return key == resolve_text(package, tag.legacy_inner_type) &&
                   value == resolve_text(package, tag.legacy_value_type);
        }
        if ((kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_ARRAY) ||
             kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_SET) ||
             kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_OPTIONAL) ||
             kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_VERSE_STRING)) &&
            tag.has_legacy_inner_type) {
            const std::string inner = resolve_text(
                package, from_public(schema.nodes[children[0]].info.type_name));
            return inner == resolve_text(package, tag.legacy_inner_type);
        }
        return true;
    }
    const std::vector<TypeNameNode>& tag_children = tag.type_tree.front().children;
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_STRUCT) &&
        children.empty()) {
        if (!record.info.has_object_ref || record.info.object_ref == 0 ||
            tag_children.empty()) {
            return true;
        }
        const libuasset::ValueResult<std::string> path =
            libuasset::resolve_object_path(package, record.info.object_ref, {});
        if (!path) {
            return false;
        }
        const std::size_t separator = path->find_last_of(".:");
        const std::string leaf = separator == std::string::npos
                                     ? *path
                                     : path->substr(separator + 1U);
        const std::string stored = tag_children[0].name_text.empty()
                                       ? resolve_text(package, tag_children[0].name)
                                       : tag_children[0].name_text;
        return leaf == stored;
    }
    if (children.empty()) {
        return true;
    }
    const auto child_matches = [&](std::uint32_t child_index,
                                   const TypeNameNode& tag_child) -> bool {
        const std::string expected = resolve_text(
            package, from_public(schema.nodes[child_index].info.type_name));
        const std::string stored = tag_child.name_text.empty()
                                       ? resolve_text(package, tag_child.name)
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
                          bool& out_name_match) {
    const SchemaNodeRecord& record = schema.nodes[node_index];
    out_name_match = record.info.name.index == tag.name.index &&
                     record.info.name.number == tag.name.number;
    if (!out_name_match) {
        return 0U;
    }
    std::uint32_t flags = LU_SCHEMA_MATCH_NAME;
    const std::string schema_type = resolve_text(package, from_public(record.info.type_name));
    const std::string tag_type = resolve_text(package, root_type_ref(tag));
    if (!schema_type.empty() && schema_type == tag_type) {
        flags |= LU_SCHEMA_MATCH_TYPE;
        if (type_tree_matches(package, schema, node_index, tag)) {
            flags |= LU_SCHEMA_MATCH_TYPE_TREE;
        }
    }
    const std::int32_t index = tag.has_array_index ? tag.array_index : 0;
    if (record.info.array_dim > 0 && index >= 0 && index < record.info.array_dim) {
        flags |= LU_SCHEMA_MATCH_ARRAY_INDEX;
    }
    return flags;
}

/** Copies a GUID into the same little-endian word layout as value nodes. */
void copy_guid(const libuasset::Guid& guid, std::uint8_t (&out)[16]) noexcept {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>(
                (words[word] >> (8U * static_cast<unsigned>(byte))) & 0xFFU);
        }
    }
}

} // namespace

lu_status lu_package_match_schema_properties(const lu_package* package,
                                             const lu_schema_list* schema,
                                             const lu_tagged_stream_range* stream,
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
                std::uint32_t best_node = GNoNode;
                std::uint32_t best_flags = 0U;
                std::size_t best_slot = 0U;
                std::size_t best_score = 0U;
                for (std::size_t slot = 0U; slot < top_level.size(); ++slot) {
                    const std::uint32_t node_index = top_level[slot];
                    bool name_match = false;
                    const std::uint32_t flags =
                        match_flags(source, *schema, node_index, tag, name_match);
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
