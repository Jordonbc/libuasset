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
    lu_property_delta_filter_summary filter_summary{};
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
constexpr std::uint32_t GFieldLegacySize =
    offsetof(lu_property_delta_field, save_property_flags);
constexpr std::uint32_t GContextLegacySize =
    offsetof(lu_property_delta_context, save_context_flags);
constexpr std::uint32_t GSaveContextAllFlags =
    LU_PROPERTY_DELTA_SAVE_CONTEXT_FILTER | LU_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE |
    LU_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE |
    LU_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING |
    LU_PROPERTY_DELTA_SAVE_CONTEXT_SERIALIZING_DEFAULTS;
constexpr std::uint32_t GSavePropertyAllFlags =
    LU_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT |
    LU_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT |
    LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT |
    LU_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED |
    LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL |
    LU_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET |
    LU_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION |
    LU_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY;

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

lu_name_ref public_name(const NameRef& reference) noexcept {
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

bool match_schema_type_node(const Package& package, const lu_schema_list& schema,
                            std::uint32_t node_index, const TypeNameNode& tag_node,
                            std::size_t depth) {
    if (depth > 32U || node_index >= schema.nodes.size()) {
        return false;
    }
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const std::string expected = resolve_text(package, from_public(record.info.type_name));
    const std::string stored = tag_node.name_text.empty()
                                   ? resolve_text(package, tag_node.name)
                                   : tag_node.name_text;
    if (record.info.kind == static_cast<std::uint32_t>(LU_SCHEMA_FIELD) &&
        expected != stored) {
        return false;
    }
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    if (children.empty()) {
        return true;
    }
    const std::vector<TypeNameNode>& tag_children = tag_node.children;
    const std::uint32_t kind = record.info.property_kind;
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_ENUM)) {
        for (const TypeNameNode& tag_child : tag_children) {
            for (std::uint32_t child_index : children) {
                if (match_schema_type_node(package, schema, child_index, tag_child, depth + 1U)) {
                    return true;
                }
            }
        }
        return false;
    }
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_MAP)) {
        return children.size() >= 2U && tag_children.size() >= 2U &&
               match_schema_type_node(package, schema, children[0], tag_children[0], depth + 1U) &&
               match_schema_type_node(package, schema, children[1], tag_children[1], depth + 1U);
    }
    return !tag_children.empty() &&
           match_schema_type_node(package, schema, children[0], tag_children[0], depth + 1U);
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
    if (tag.modern) {
        return !tag.type_tree.empty() &&
               match_schema_type_node(package, schema, node_index, tag.type_tree.front(), 0U);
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
    return false;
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
        libuasset::decode_tagged_property_value(package, tag, bytes, package.limits);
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
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Package, context and output are required", GSection);
            }
            if (context->struct_size != GContextLegacySize &&
                context->struct_size != sizeof(*context)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid delta context structure", GSection);
            }
            if (context->field_count != 0U && context->fields == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid delta context structure", GSection);
            }
            std::uint32_t save_context_flags = 0U;
            const lu_property_delta_flag_policy* flag_policy = nullptr;
            if (context->struct_size == sizeof(*context)) {
                if (context->reserved0 != 0U ||
                    (context->save_context_flags & ~GSaveContextAllFlags) != 0U) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid delta save-context flags", GSection);
                }
                save_context_flags = context->save_context_flags;
                if ((save_context_flags & LU_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE) != 0U &&
                    (save_context_flags & LU_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE) == 0U) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "PIE duplication requires the duplication archive context", GSection);
                }
                flag_policy = context->flag_policy;
                if (flag_policy != nullptr &&
                    (flag_policy->struct_size != sizeof(*flag_policy) ||
                     flag_policy->reserved0 != 0U)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid delta flag policy structure", GSection);
                }
            }
            const Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            for (std::uint32_t index = 0U; index < context->field_count; ++index) {
                const lu_property_delta_field& field = context->fields[index];
                if ((field.struct_size != GFieldLegacySize &&
                     field.struct_size != sizeof(field)) ||
                    (field.flags & ~GFieldAllFlags) != 0U ||
                    (field.flags & (LU_PROPERTY_DELTA_HAS_NAME |
                                    LU_PROPERTY_DELTA_HAS_SCHEMA_NODE |
                                    LU_PROPERTY_DELTA_HAS_PROPERTY_GUID)) == 0U ||
                    ((field.flags & LU_PROPERTY_DELTA_HAS_DEFAULT_VALUE) != 0U &&
                     field.default_value == nullptr && field.default_value_size != 0U)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid delta field record", GSection);
                }
                if (field.struct_size == sizeof(field) &&
                    (field.reserved0 != 0U ||
                     (field.save_property_flags & ~GSavePropertyAllFlags) != 0U)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid delta field save classification", GSection);
                }
                if ((field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U &&
                    (schema == nullptr || field.schema_node_index >= schema->nodes.size() ||
                     schema->nodes[field.schema_node_index].info.kind !=
                         static_cast<std::uint32_t>(LU_SCHEMA_FIELD))) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Delta field schema node is invalid", GSection);
                }
            }
            std::unique_ptr<lu_property_delta_result> result =
                std::make_unique<lu_property_delta_result>();
            result->summary.struct_size = sizeof(result->summary);
            result->summary.field_count = context->field_count;
            result->summary.export_index = export_index;
            result->filter_summary.struct_size = sizeof(result->filter_summary);
            result->filter_summary.save_context_flags = save_context_flags;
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
                std::uint32_t classification =
                    field.struct_size == sizeof(field) ? field.save_property_flags : 0U;
                if (flag_policy != nullptr && schema != nullptr &&
                    (field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U) {
                    const std::uint64_t raw =
                        schema->nodes[field.schema_node_index].info.property_flags;
                    const auto mask = [&](std::uint64_t bits, std::uint32_t category) {
                        if ((raw & bits) != 0U) {
                            classification |= category;
                        }
                    };
                    mask(flag_policy->transient_mask, LU_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT);
                    mask(flag_policy->duplicate_transient_mask, LU_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT);
                    mask(flag_policy->non_pie_duplicate_transient_mask, LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT);
                    mask(flag_policy->deprecated_mask, LU_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED);
                    mask(flag_policy->non_transactional_mask, LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL);
                    mask(flag_policy->development_asset_mask, LU_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET);
                    mask(flag_policy->skip_serialization_mask, LU_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION);
                    mask(flag_policy->editor_only_mask, LU_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY);
                }
                if (classification != 0U) {
                    ++result->filter_summary.classified_count;
                }
                const auto mark = [&](std::uint32_t category, std::uint32_t flag,
                                      std::uint32_t lu_property_delta_filter_summary::*counter) {
                    if ((classification & category) != 0U) {
                        out.flags |= flag;
                        ++(result->filter_summary.*counter);
                    }
                };
                mark(LU_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT, LU_PROPERTY_DELTA_CLASSIFIED_TRANSIENT, &lu_property_delta_filter_summary::transient_count);
                mark(LU_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT, LU_PROPERTY_DELTA_CLASSIFIED_DUPLICATE_TRANSIENT, &lu_property_delta_filter_summary::duplicate_transient_count);
                mark(LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT, LU_PROPERTY_DELTA_CLASSIFIED_NON_PIE_DUPLICATE_TRANSIENT, &lu_property_delta_filter_summary::non_pie_duplicate_transient_count);
                mark(LU_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED, LU_PROPERTY_DELTA_CLASSIFIED_DEPRECATED, &lu_property_delta_filter_summary::deprecated_count);
                mark(LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL, LU_PROPERTY_DELTA_CLASSIFIED_NON_TRANSACTIONAL, &lu_property_delta_filter_summary::non_transactional_count);
                mark(LU_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET, LU_PROPERTY_DELTA_CLASSIFIED_DEVELOPMENT_ASSET, &lu_property_delta_filter_summary::development_asset_count);
                mark(LU_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION, LU_PROPERTY_DELTA_CLASSIFIED_SKIP_SERIALIZATION, &lu_property_delta_filter_summary::skip_serialization_count);
                mark(LU_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY, LU_PROPERTY_DELTA_CLASSIFIED_EDITOR_ONLY, &lu_property_delta_filter_summary::editor_only_count);
                const bool filter = (save_context_flags &
                                     LU_PROPERTY_DELTA_SAVE_CONTEXT_FILTER) != 0U;
                const bool duplicate = (save_context_flags &
                                        LU_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE) != 0U;
                const bool pie = (save_context_flags &
                                  LU_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE) != 0U;
                const bool defaults = (save_context_flags &
                                       LU_PROPERTY_DELTA_SAVE_CONTEXT_SERIALIZING_DEFAULTS) != 0U;
                const bool editor =
                    (save_context_flags &
                     LU_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING) != 0U;
                const bool filtered =
                    filter && (((classification & LU_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT) != 0U &&
                                !defaults) ||
                               ((classification &
                                 LU_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT) != 0U &&
                                duplicate) ||
                               ((classification &
                                 LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT) !=
                                    0U &&
                                duplicate && !pie) ||
                               ((classification & LU_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY) !=
                                    0U &&
                                editor));
                if (filtered) {
                    out.flags |= LU_PROPERTY_DELTA_FILTERED;
                    ++result->filter_summary.filtered_count;
                }
            }

            const bool empty_script_range =
                source.summary.versions.ue5_at_least(
                    libuasset::ue5_version::kScriptSerializationOffset) &&
                source.exports.entries()[export_index].has_script_offsets &&
                source.exports.entries()[export_index].script_serialization_start_offset == 0 &&
                source.exports.entries()[export_index].script_serialization_end_offset == 0;
            ValueResult<libuasset::ObjectPayloadSnapshot> frame =
                libuasset::decode_object_payload(source, export_index);
            bool has_script = false;
            if (frame) {
                has_script = frame->info.has_script_block != 0U;
            } else if (empty_script_range &&
                       frame.error().category == libuasset::ErrorCategory::unsupported_operation) {
                has_script = false;
            } else {
                return set_error(error, frame.error());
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
                        script, true, versions, source.names, source.limits, diagnostics,
                        source.byte_swapped, false);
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
                } else if ((field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U &&
                           !match_schema_tree(source, *schema, field.schema_node_index, tag)) {
                    return false;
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
                if ((field.flags & LU_PROPERTY_DELTA_HAS_ARRAY_INDEX) != 0U) {
                    const std::int32_t effective =
                        tag.has_array_index ? tag.array_index : 0;
                    if (effective != field.array_index) {
                        return false;
                    }
                }
                return true;
            };

            /* Mark fields matched by any multi-field tag as ambiguous before
             * assigning values so results do not depend on tag order. */
            for (std::size_t tag_index = 0U; tag_index < tags.size(); ++tag_index) {
                std::uint32_t first_match = GNoTag;
                for (std::uint32_t field_index = 0U; field_index < context->field_count;
                     ++field_index) {
                    if (!field_matches_tag(field_index, tags[tag_index])) {
                        continue;
                    }
                    if (first_match == GNoTag) {
                        first_match = field_index;
                        continue;
                    }
                    if ((result->fields[first_match].flags & LU_PROPERTY_DELTA_AMBIGUOUS) == 0U) {
                        result->fields[first_match].flags |= LU_PROPERTY_DELTA_AMBIGUOUS;
                        ++result->summary.ambiguous_count;
                    }
                    if ((result->fields[field_index].flags & LU_PROPERTY_DELTA_AMBIGUOUS) == 0U) {
                        result->fields[field_index].flags |= LU_PROPERTY_DELTA_AMBIGUOUS;
                        ++result->summary.ambiguous_count;
                    }
                }
            }
            for (std::size_t tag_index = 0U; tag_index < tags.size(); ++tag_index) {
                std::uint32_t field_index = GNoTag;
                bool multiple = false;
                for (std::uint32_t candidate = 0U; candidate < context->field_count; ++candidate) {
                    if (!field_matches_tag(candidate, tags[tag_index])) {
                        continue;
                    }
                    if (field_index == GNoTag) {
                        field_index = candidate;
                    } else {
                        multiple = true;
                        break;
                    }
                }
                if (field_index == GNoTag) {
                    ++result->summary.unmatched_tag_count;
                    continue;
                }
                if (multiple) {
                    continue;
                }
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
                field_result.has_tag_identity = 1U;
                field_result.tag_name = public_name(tag.name);
                field_result.tag_root_type = public_name(tag_root_type(tag));
                field_result.tag_array_index = tag.has_array_index ? tag.array_index : 0;
                field_result.tag_has_array_index = tag.has_array_index ? 1U : 0U;
                field_result.tag_has_property_guid = tag.has_property_guid ? 1U : 0U;
                if (tag.has_property_guid) {
                    copy_guid(tag.property_guid, field_result.tag_property_guid);
                }
                if (tag.has_property_guid &&
                    (field.flags & LU_PROPERTY_DELTA_HAS_PROPERTY_GUID) != 0U) {
                    std::uint8_t bytes[16] = {};
                    copy_guid(tag.property_guid, bytes);
                    bool has_effective_name = false;
                    NameRef effective_name{};
                    if ((field.flags & LU_PROPERTY_DELTA_HAS_NAME) != 0U) {
                        effective_name = from_public(field.name);
                        has_effective_name = true;
                    } else if ((field.flags & LU_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U) {
                        effective_name =
                            from_public(schema->nodes[field.schema_node_index].info.name);
                        has_effective_name = true;
                    }
                    if (std::memcmp(bytes, field.property_guid, sizeof(bytes)) == 0 &&
                        has_effective_name &&
                        (tag.name.index != effective_name.index ||
                         tag.name.number != effective_name.number)) {
                        field_result.flags |= LU_PROPERTY_DELTA_GUID_REDIRECTED;
                        ++result->summary.guid_redirected_count;
                    }
                }
                if (tag.skipped_serialize) {
                    field_result.flags |= LU_PROPERTY_DELTA_SKIPPED_SERIALIZE;
                    ++result->summary.skipped_tag_count;
                    if ((field.flags & LU_PROPERTY_DELTA_HAS_DEFAULT_VALUE) == 0U) {
                        return tagged_error(
                            error, LU_ERROR_SCHEMA_UNRESOLVED,
                            "SkippedSerialize tag requires a caller-provided default value",
                            GSection);
                    }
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
                                                            source.limits);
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
                } else if ((field_result.flags & LU_PROPERTY_DELTA_FILTERED) != 0U) {
                    continue;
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

lu_status lu_property_delta_result_get_filter_summary(
    const lu_property_delta_result* result, lu_property_delta_filter_summary* out_summary,
    lu_error* error) {
    if (result == nullptr || out_summary == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Result and output are required",
                            GSection);
    }
    *out_summary = result->filter_summary;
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
