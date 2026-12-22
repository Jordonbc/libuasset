#include "libuasset/libuasset_property_delta.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "c_api_schema_internal.h"
#include "c_api_tagged_internal.h"
#include "c_api_values_internal.h"
#include "object_payload.h"
#include "properties.h"
#include "property_values.h"

/** Owned logical property delta result. */
struct lu_property_delta_result {
    lu_property_delta_summary summary{};
    std::vector<lu_property_delta_field_result> fields;
    std::vector<lu_property_value*> values;

    ~lu_property_delta_result() {
        for (lu_property_value* value : values) {
            delete value;
        }
    }
};

namespace {

constexpr const char* GSection = "property-delta";
constexpr std::uint32_t GNoTag = UINT32_MAX;
constexpr std::uint32_t GNoSchemaNode = LU_SCHEMA_NO_INDEX;
constexpr std::uint32_t GFieldAllFlags =
    LU_PROPERTY_DELTA_HAS_NAME | LU_PROPERTY_DELTA_HAS_ROOT_TYPE |
    LU_PROPERTY_DELTA_HAS_PROPERTY_GUID | LU_PROPERTY_DELTA_HAS_ARRAY_INDEX |
    LU_PROPERTY_DELTA_HAS_DEFAULT_VALUE | LU_PROPERTY_DELTA_HAS_SCHEMA_NODE;

using libuasset::DecodedPropertyValue;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::SchemaNodeRecord;
using libuasset::TaggedPropertyTag;
using libuasset::TypeNameNode;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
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

void copy_guid(const libuasset::Guid& guid, std::uint8_t (&out)[16]) noexcept {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>(
                (words[word] >> (8U * static_cast<unsigned>(byte))) & 0xFFU);
        }
    }
}

std::string resolve_text(const Package& package, const NameRef& reference) {
    const ValueResult<std::string> text = libuasset::resolve_name_ref(package, reference);
    return text ? *text : std::string();
}

NameRef tag_root_type(const TaggedPropertyTag& tag) noexcept {
    if (tag.modern && !tag.type_tree.empty()) {
        return tag.type_tree.front().name;
    }
    return tag.legacy_type;
}

std::vector<std::uint32_t> schema_field_children(const lu_schema_list& schema,
                                                 std::uint32_t node_index) {
    std::vector<std::uint32_t> children;
    if (node_index >= schema.nodes.size()) {
        return children;
    }
    std::uint32_t child = schema.nodes[node_index].info.first_child;
    while (child != GNoSchemaNode && child < schema.nodes.size()) {
        if (schema.nodes[child].info.kind == static_cast<std::uint32_t>(LU_SCHEMA_FIELD)) {
            children.push_back(child);
        }
        child = schema.nodes[child].info.next_sibling;
    }
    return children;
}

bool match_schema_tree(const Package& package, const lu_schema_list& schema,
                       std::uint32_t node_index, const TaggedPropertyTag& tag) {
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const NameRef tag_root = tag_root_type(tag);
    const std::string expected_root = resolve_text(package, from_public(record.info.type_name));
    const std::string stored_root = resolve_text(package, tag_root);
    if (record.info.kind == static_cast<std::uint32_t>(LU_SCHEMA_FIELD) &&
        expected_root != stored_root) {
        return false;
    }
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    if (!tag.modern) {
        if (children.empty()) {
            return true;
        }
        if (record.info.property_kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_MAP) &&
            tag.has_legacy_value_type && children.size() >= 2U) {
            return resolve_text(package, from_public(schema.nodes[children[0]].info.type_name)) ==
                       resolve_text(package, tag.legacy_inner_type) &&
                   resolve_text(package, from_public(schema.nodes[children[1]].info.type_name)) ==
                       resolve_text(package, tag.legacy_value_type);
        }
        if (tag.has_legacy_inner_type) {
            return resolve_text(package, from_public(schema.nodes[children[0]].info.type_name)) ==
                   resolve_text(package, tag.legacy_inner_type);
        }
        return true;
    }
    const std::vector<TypeNameNode>& tag_children = tag.type_tree.front().children;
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
    const std::uint32_t kind = record.info.property_kind;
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
    return !tag_children.empty() && child_matches(children[0], tag_children[0]);
}

/** Builds the synthetic modern type tree for a schema node default decode. */
TypeNameNode schema_type_node(const Package& package, const lu_schema_list& schema,
                              std::uint32_t node_index, std::size_t depth) {
    TypeNameNode node;
    if (node_index >= schema.nodes.size() || depth > 32U) {
        return node;
    }
    node.name = from_public(schema.nodes[node_index].info.type_name);
    node.name_text = resolve_text(package, node.name);
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    node.inner_count = static_cast<std::int32_t>(children.size());
    node.children.reserve(children.size());
    for (std::uint32_t child : children) {
        node.children.push_back(schema_type_node(package, schema, child, depth + 1U));
    }
    return node;
}

lu_status decode_default_value(const Package& package, const lu_property_delta_field& field,
                               const lu_schema_list* schema, std::uint32_t schema_node_index,
                               bool has_schema_node, const NameRef& name, const NameRef& root_type,
                               lu_property_value** out_value, lu_error* error) {
    TaggedPropertyTag tag;
    tag.name = name;
    tag.modern = true;
    tag.size = static_cast<std::int32_t>(field.default_value_size);
    tag.value_size = field.default_value_size;
    tag.has_value_bytes = true;
    TypeNameNode root;
    root.name = root_type;
    root.name_text = resolve_text(package, root_type);
    if (has_schema_node && schema != nullptr) {
        root = schema_type_node(package, *schema, schema_node_index, 0U);
    }
    root.inner_count = static_cast<std::int32_t>(root.children.size());
    tag.root_type_name = root.name_text;
    tag.type_tree.push_back(std::move(root));
    std::span<const std::uint8_t> bytes;
    if (field.default_value_size != 0U) {
        bytes = std::span<const std::uint8_t>(field.default_value, field.default_value_size);
    }
    if (tag.root_type_name == "BoolProperty") {
        if (field.default_value_size == 0U) {
            tag.bool_true = false;
        } else if (field.default_value_size == 1U && field.default_value != nullptr &&
                   field.default_value[0] <= 1U) {
            tag.bool_true = field.default_value[0] != 0U;
        } else {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "BoolProperty default value must be empty or one 0/1 byte",
                                GSection);
        }
        bytes = {};
    }
    ValueResult<DecodedPropertyValue> decoded =
        libuasset::decode_tagged_property_value(package, tag, bytes, libuasset::ParseLimits{});
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    *out_value = new lu_property_value{std::move(*decoded)};
    return LU_OK;
}

} // namespace

lu_status lu_package_resolve_property_delta(const lu_package* package, uint32_t export_index,
                                            const lu_schema_list* schema,
                                            const lu_property_delta_context* context,
                                            lu_property_delta_result** out_result,
                                            lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || context == nullptr || out_result == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, context and output are required", GSection);
            }
            if (context->struct_size != sizeof(*context) ||
                (context->field_count != 0U && context->fields == nullptr)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid delta context structure", GSection);
            }
            const Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            for (std::uint32_t index = 0U; index < context->field_count; ++index) {
                const lu_property_delta_field& field = context->fields[index];
                if (field.struct_size != sizeof(field) || (field.flags & ~GFieldAllFlags) != 0U ||
                    (field.flags & (LU_PROPERTY_DELTA_HAS_NAME |
                                    LU_PROPERTY_DELTA_HAS_SCHEMA_NODE |
                                    LU_PROPERTY_DELTA_HAS_PROPERTY_GUID)) == 0U ||
                    ((field.flags & LU_PROPERTY_DELTA_HAS_DEFAULT_VALUE) != 0U &&
                     field.default_value == nullptr && field.default_value_size != 0U)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Invalid delta field record", GSection);
                }
                if ((field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U &&
                    (schema == nullptr || field.schema_node_index >= schema->nodes.size() ||
                     schema->nodes[field.schema_node_index].info.kind !=
                         static_cast<std::uint32_t>(LU_SCHEMA_FIELD))) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Delta field schema node is invalid", GSection);
                }
            }
            std::unique_ptr<lu_property_delta_result> result =
                std::make_unique<lu_property_delta_result>();
            result->summary.struct_size = sizeof(result->summary);
            result->summary.field_count = context->field_count;
            result->summary.export_index = export_index;
            result->fields.resize(context->field_count);
            result->values.assign(context->field_count, nullptr);
            for (std::uint32_t index = 0U; index < context->field_count; ++index) {
                lu_property_delta_field_result& out = result->fields[index];
                out.struct_size = sizeof(out);
                out.field_index = index;
                out.tag_ordinal = GNoTag;
                out.schema_node_index = GNoSchemaNode;
                const lu_property_delta_field& field = context->fields[index];
                if ((field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U) {
                    const SchemaNodeRecord& node = schema->nodes[field.schema_node_index];
                    out.schema_node_index = field.schema_node_index;
                    out.name = node.info.name;
                    out.root_type = node.info.type_name;
                    out.array_index = (field.flags & LU_PROPERTY_DELTA_HAS_ARRAY_INDEX) != 0U
                                          ? field.array_index
                                          : 0;
                    out.has_schema_identity = 1U;
                } else {
                    if ((field.flags & LU_PROPERTY_DELTA_HAS_NAME) != 0U) {
                        out.name = field.name;
                    }
                    if ((field.flags & LU_PROPERTY_DELTA_HAS_ROOT_TYPE) != 0U) {
                        out.root_type = field.root_type;
                    }
                    out.array_index = (field.flags & LU_PROPERTY_DELTA_HAS_ARRAY_INDEX) != 0U
                                          ? field.array_index
                                          : 0;
                }
                if ((field.flags & LU_PROPERTY_DELTA_HAS_PROPERTY_GUID) != 0U) {
                    out.has_property_guid = 1U;
                    std::memcpy(out.property_guid, field.property_guid, sizeof(out.property_guid));
                }
            }

            ValueResult<libuasset::ObjectPayloadSnapshot> frame =
                libuasset::decode_object_payload(source, export_index);
            bool has_script = false;
            if (frame) {
                has_script = frame->info.has_script_block != 0U;
            } else {
                const bool empty_script_range =
                    source.summary.versions.ue5_at_least(
                        libuasset::ue5_version::kScriptSerializationOffset) &&
                    source.exports.entries()[export_index].has_script_offsets &&
                    source.exports.entries()[export_index].script_serialization_start_offset == 0 &&
                    source.exports.entries()[export_index].script_serialization_end_offset == 0;
                if (!empty_script_range) {
                    return set_error(error, frame.error());
                }
            }
            result->summary.has_script_block = has_script ? 1U : 0U;
            std::vector<TaggedPropertyTag> tags;
            std::vector<const std::uint8_t*> tag_values;
            std::vector<std::size_t> tag_value_sizes;
            std::span<const std::uint8_t> payload;
            std::span<const std::uint8_t> script;
            std::uint64_t script_offset = 0U;
            if (has_script) {
                if (!source.get_export_payload(export_index, payload) ||
                    frame->info.script_offset > payload.size() ||
                    frame->info.script_size > payload.size() - frame->info.script_offset) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "Export payload is unavailable for script range", GSection);
                }
                script_offset = frame->info.script_offset;
                script = payload.subspan(static_cast<std::size_t>(script_offset),
                                         static_cast<std::size_t>(frame->info.script_size));
                const libuasset::VersionView versions(source.summary.versions,
                                                      source.summary.custom_versions);
                libuasset::Diagnostics diagnostics;
                ValueResult<libuasset::TaggedPropertyStream> parsed =
                    libuasset::parse_tagged_property_stream(
                        script, true, versions, source.names, libuasset::ParseLimits{},
                        diagnostics, source.byte_swapped, false);
                if (!parsed) {
                    return set_error(error, parsed.error());
                }
                if (parsed->consumed_size != script.size()) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "Script stream does not end at None", GSection);
                }
                for (const TaggedPropertyTag& tag : parsed->properties) {
                    if (tag.terminator) {
                        break;
                    }
                    tags.push_back(tag);
                    const std::uint8_t* value_ptr = nullptr;
                    std::size_t value_size = 0U;
                    if (tag.has_value_bytes && tag.value_offset <= script.size() &&
                        tag.value_size <= script.size() - tag.value_offset) {
                        value_ptr = script.data() + tag.value_offset;
                        value_size = static_cast<std::size_t>(tag.value_size);
                    }
                    tag_values.push_back(value_ptr);
                    tag_value_sizes.push_back(value_size);
                }
            }

            auto field_matches_tag = [&](std::uint32_t field_index,
                                         const TaggedPropertyTag& tag) -> bool {
                const lu_property_delta_field& field = context->fields[field_index];
                const lu_property_delta_field_result& identity = result->fields[field_index];
                bool matched = false;
                bool guid_match = false;
                if ((field.flags & LU_PROPERTY_DELTA_HAS_PROPERTY_GUID) != 0U &&
                    tag.has_property_guid) {
                    std::uint8_t bytes[16] = {};
                    copy_guid(tag.property_guid, bytes);
                    if (std::memcmp(bytes, field.property_guid, sizeof(bytes)) == 0) {
                        guid_match = true;
                        matched = true;
                    }
                }
                if (!guid_match) {
                    if ((field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U) {
                        const SchemaNodeRecord& node = schema->nodes[field.schema_node_index];
                        if (tag.name.index != node.info.name.index ||
                            tag.name.number != node.info.name.number) {
                            return false;
                        }
                        if (!match_schema_tree(source, *schema, field.schema_node_index, tag)) {
                            return false;
                        }
                        matched = true;
                    } else if ((field.flags & LU_PROPERTY_DELTA_HAS_NAME) != 0U) {
                        if (tag.name.index != field.name.index ||
                            tag.name.number != field.name.number) {
                            return false;
                        }
                        matched = true;
                    } else {
                        return false;
                    }
                }
                if (!matched) {
                    return false;
                }
                if ((field.flags & LU_PROPERTY_DELTA_HAS_ROOT_TYPE) != 0U &&
                    (field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) == 0U) {
                    const NameRef root = tag_root_type(tag);
                    if (root.index != field.root_type.index ||
                        root.number != field.root_type.number) {
                        return false;
                    }
                }
                if ((field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) == 0U &&
                    (field.flags & LU_PROPERTY_DELTA_HAS_ROOT_TYPE) != 0U) {
                    const NameRef root = tag_root_type(tag);
                    if (root.index != field.root_type.index ||
                        root.number != field.root_type.number) {
                        return false;
                    }
                }
                if ((field.flags & LU_PROPERTY_DELTA_HAS_ARRAY_INDEX) != 0U) {
                    const std::int32_t effective =
                        tag.has_array_index ? tag.array_index : 0;
                    if (effective != field.array_index) {
                        return false;
                    }
                }
                if (guid_match && (field.flags & LU_PROPERTY_DELTA_HAS_NAME) != 0U &&
                    (field.flags & LU_PROPERTY_DELTA_HAS_PROPERTY_GUID) != 0U) {
                    (void)identity;
                }
                return true;
            };

            std::vector<std::vector<std::uint32_t>> tag_matches(tags.size());
            for (std::size_t tag_index = 0U; tag_index < tags.size(); ++tag_index) {
                for (std::uint32_t field_index = 0U; field_index < context->field_count;
                     ++field_index) {
                    if (field_matches_tag(field_index, tags[tag_index])) {
                        tag_matches[tag_index].push_back(field_index);
                    }
                }
            }
            for (std::size_t tag_index = 0U; tag_index < tags.size(); ++tag_index) {
                const std::vector<std::uint32_t>& fields = tag_matches[tag_index];
                if (fields.empty()) {
                    ++result->summary.unmatched_tag_count;
                    continue;
                }
                if (fields.size() > 1U) {
                    for (std::uint32_t field_index : fields) {
                        lu_property_delta_field_result& field_result =
                            result->fields[field_index];
                        if ((field_result.flags & LU_PROPERTY_DELTA_AMBIGUOUS) == 0U) {
                            field_result.flags |= LU_PROPERTY_DELTA_AMBIGUOUS;
                            ++result->summary.ambiguous_count;
                        }
                    }
                    continue;
                }
                const std::uint32_t field_index = fields[0];
                lu_property_delta_field_result& field_result = result->fields[field_index];
                if ((field_result.flags & LU_PROPERTY_DELTA_AMBIGUOUS) != 0U) {
                    continue;
                }
                if (field_result.tag_ordinal != GNoTag) {
                    ++field_result.matched_tag_count;
                    if ((field_result.flags & LU_PROPERTY_DELTA_DUPLICATE_TAGS) == 0U) {
                        field_result.flags |= LU_PROPERTY_DELTA_DUPLICATE_TAGS;
                        ++result->summary.duplicate_tag_count;
                    }
                    continue;
                }
                field_result.tag_ordinal = static_cast<std::uint32_t>(tag_index);
                field_result.matched_tag_count = 1U;
                const TaggedPropertyTag& tag = tags[tag_index];
                const lu_property_delta_field& field = context->fields[field_index];
                if (tag.has_property_guid &&
                    (field.flags & LU_PROPERTY_DELTA_HAS_PROPERTY_GUID) != 0U) {
                    std::uint8_t bytes[16] = {};
                    copy_guid(tag.property_guid, bytes);
                    if (std::memcmp(bytes, field.property_guid, sizeof(bytes)) == 0 &&
                        ((field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) == 0U &&
                         (field.flags & LU_PROPERTY_DELTA_HAS_NAME) != 0U
                             ? (tag.name.index != field.name.index ||
                                tag.name.number != field.name.number)
                             : false)) {
                        field_result.flags |= LU_PROPERTY_DELTA_GUID_REDIRECTED;
                        ++result->summary.guid_redirected_count;
                    }
                }
                if (tag.skipped_serialize) {
                    field_result.flags |= LU_PROPERTY_DELTA_SKIPPED_SERIALIZE;
                    ++result->summary.skipped_tag_count;
                    if ((field.flags & LU_PROPERTY_DELTA_HAS_DEFAULT_VALUE) != 0U) {
                        lu_property_value* default_value = nullptr;
                        const lu_status status = decode_default_value(
                            source, field, schema, field_result.schema_node_index,
                            (field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U,
                            from_public(field_result.name), from_public(field_result.root_type),
                            &default_value, error);
                        if (status != LU_OK) {
                            return status;
                        }
                        result->values[field_index] = default_value;
                        field_result.flags |= LU_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED;
                        field_result.has_value = 1U;
                        ++result->summary.reconstructed_default_count;
                    } else {
                        field_result.flags |= LU_PROPERTY_DELTA_UNRESOLVED;
                        ++result->summary.unresolved_count;
                    }
                    continue;
                }
                if (tag_values[tag_index] == nullptr && tag.has_value_bytes) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "Matched tag value region is out of bounds", GSection);
                }
                std::span<const std::uint8_t> value_bytes;
                if (tag_values[tag_index] != nullptr && tag_value_sizes[tag_index] != 0U) {
                    value_bytes = std::span<const std::uint8_t>(tag_values[tag_index],
                                                                tag_value_sizes[tag_index]);
                }
                ValueResult<DecodedPropertyValue> decoded =
                    libuasset::decode_tagged_property_value(source, tag, value_bytes,
                                                            libuasset::ParseLimits{});
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                result->values[field_index] = new lu_property_value{std::move(*decoded)};
                field_result.has_value = 1U;
                field_result.flags |= LU_PROPERTY_DELTA_PRESENT;
                ++result->summary.present_count;
            }
            for (std::uint32_t field_index = 0U; field_index < context->field_count;
                 ++field_index) {
                lu_property_delta_field_result& field_result = result->fields[field_index];
                if ((field_result.flags & (LU_PROPERTY_DELTA_PRESENT |
                                           LU_PROPERTY_DELTA_AMBIGUOUS)) != 0U ||
                    field_result.tag_ordinal != GNoTag) {
                    continue;
                }
                const lu_property_delta_field& field = context->fields[field_index];
                if ((field.flags & LU_PROPERTY_DELTA_HAS_DEFAULT_VALUE) != 0U) {
                    lu_property_value* default_value = nullptr;
                    const lu_status status = decode_default_value(
                        source, field, schema, field_result.schema_node_index,
                        (field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U,
                        from_public(field_result.name), from_public(field_result.root_type),
                        &default_value, error);
                    if (status != LU_OK) {
                        return status;
                    }
                    result->values[field_index] = default_value;
                    field_result.flags |= LU_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED;
                    field_result.has_value = 1U;
                    ++result->summary.reconstructed_default_count;
                } else {
                    field_result.flags |= LU_PROPERTY_DELTA_UNRESOLVED;
                    ++result->summary.unresolved_count;
                }
            }
            *out_result = result.release();
            return LU_OK;
        },
        GSection, "Unexpected property delta resolution failure");
}

lu_status lu_property_delta_result_get_summary(const lu_property_delta_result* result,
                                               lu_property_delta_summary* out_summary,
                                               lu_error* error) {
    if (result == nullptr || out_summary == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Result and output are required",
                            GSection);
    }
    *out_summary = result->summary;
    out_summary->struct_size = sizeof(*out_summary);
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

uint32_t lu_property_delta_result_field_count(const lu_property_delta_result* result) {
    return result == nullptr ? 0U : static_cast<uint32_t>(result->fields.size());
}

lu_status lu_property_delta_result_get_field(const lu_property_delta_result* result,
                                             uint32_t field_index,
                                             lu_property_delta_field_result* out,
                                             lu_error* error) {
    if (result == nullptr || out == nullptr || field_index >= result->fields.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid delta field index or output", GSection);
    }
    *out = result->fields[field_index];
    out->struct_size = sizeof(*out);
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

lu_status lu_property_delta_result_get_value(const lu_property_delta_result* result,
                                             uint32_t field_index,
                                             const lu_property_value** out_value,
                                             lu_error* error) {
    if (result == nullptr || out_value == nullptr || field_index >= result->values.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid delta value index or output", GSection);
    }
    *out_value = result->values[field_index];
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

void lu_property_delta_result_release(lu_property_delta_result* result) {
    delete result;
}
