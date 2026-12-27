// SPDX-License-Identifier: MPL-2.0

#include "property/property_delta_internal.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "objects/object_payload.h"
#include "property/properties.h"
#include "property/property_values.h"
#include "schema/schema_list.h"
#include "schema/schema_node_view.h"

namespace libuasset::property_delta_detail {
namespace {

constexpr const char* GSection = "property-delta";
constexpr std::uint32_t GNoTag = UINT32_MAX;
constexpr std::uint32_t GNoSchemaNode = GSchemaNoIndex;
constexpr std::size_t GMaxSchemaMatchDepth = 32U;

} // namespace

void copy_guid(const Guid& guid, std::uint8_t (&out)[16]) noexcept {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>(
                (words[word] >> (8U * static_cast<unsigned>(byte))) & 0xFFU);
        }
    }
}

std::string resolve_text(const Package& package, const NameRef& reference) {
    const ValueResult<std::string> text = resolve_name_ref(package, reference);
    return text ? *text : std::string();
}

NameRef tag_root_type(const TaggedPropertyTag& tag) noexcept {
    if (tag.modern && !tag.type_tree.empty()) {
        return tag.type_tree.front().name;
    }
    return tag.legacy_type;
}

std::vector<std::uint32_t> schema_field_children(const schema_detail::SchemaNodeView& schema,
                                                 std::uint32_t node_index) {
    std::vector<std::uint32_t> children;
    if (node_index >= schema.nodes.size()) {
        return children;
    }
    std::uint32_t child = schema.nodes[node_index].info.first_child;
    while (child != GNoSchemaNode && child < schema.nodes.size()) {
        if (schema.nodes[child].info.kind == static_cast<std::uint32_t>(GSchemaKindField)) {
            children.push_back(child);
        }
        child = schema.nodes[child].info.next_sibling;
    }
    return children;
}

bool match_schema_type_node(const Package& package, const schema_detail::SchemaNodeView& schema,
                            const std::vector<const Package*>* schema_node_packages,
                            std::uint32_t node_index, const TypeNameNode& tag_node,
                            std::size_t depth) {
    if (depth > GMaxSchemaMatchDepth || node_index >= schema.nodes.size()) {
        return false;
    }
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const Package& node_package =
        schema_detail::schema_package_for_node(schema_node_packages, node_index, package);
    const std::string expected = resolve_text(
        node_package, NameRef{record.info.type_name.index, record.info.type_name.number});
    const std::string stored =
        tag_node.name_text.empty() ? resolve_text(package, tag_node.name) : tag_node.name_text;
    if (record.info.kind == static_cast<std::uint32_t>(GSchemaKindField) && expected != stored) {
        return false;
    }
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    if (children.empty()) {
        return true;
    }
    const std::vector<TypeNameNode>& tag_children = tag_node.children;
    const std::uint32_t kind = record.info.property_kind;
    if (kind == static_cast<std::uint32_t>(GSchemaPropertyEnum)) {
        for (const TypeNameNode& tag_child : tag_children) {
            for (std::uint32_t child_index : children) {
                if (match_schema_type_node(package, schema, schema_node_packages, child_index,
                                           tag_child, depth + 1U)) {
                    return true;
                }
            }
        }
        return false;
    }
    if (kind == static_cast<std::uint32_t>(GSchemaPropertyMap)) {
        return children.size() >= 2U && tag_children.size() >= 2U &&
               match_schema_type_node(package, schema, schema_node_packages, children[0],
                                      tag_children[0], depth + 1U) &&
               match_schema_type_node(package, schema, schema_node_packages, children[1],
                                      tag_children[1], depth + 1U);
    }
    return !tag_children.empty() &&
           match_schema_type_node(package, schema, schema_node_packages, children[0],
                                  tag_children[0], depth + 1U);
}

bool match_schema_tree(const Package& package, const schema_detail::SchemaNodeView& schema,
                       const std::vector<const Package*>* schema_node_packages,
                       std::uint32_t node_index, const TaggedPropertyTag& tag) {
    if (node_index >= schema.nodes.size()) {
        return false;
    }
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const Package& node_package =
        schema_detail::schema_package_for_node(schema_node_packages, node_index, package);
    const NameRef tag_root = tag_root_type(tag);
    const std::string expected_root = resolve_text(
        node_package, NameRef{record.info.type_name.index, record.info.type_name.number});
    const std::string stored_root = resolve_text(package, tag_root);
    if (record.info.kind == static_cast<std::uint32_t>(GSchemaKindField) &&
        expected_root != stored_root) {
        return false;
    }
    if (tag.modern) {
        return !tag.type_tree.empty() &&
               match_schema_type_node(package, schema, schema_node_packages, node_index,
                                      tag.type_tree.front(), 0U);
    }
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    if (!tag.modern) {
        if (children.empty()) {
            return true;
        }
        if (record.info.property_kind == static_cast<std::uint32_t>(GSchemaPropertyMap) &&
            tag.has_legacy_value_type && children.size() >= 2U) {
            const Package& key_package =
                schema_detail::schema_package_for_node(schema_node_packages, children[0], package);
            const Package& value_package =
                schema_detail::schema_package_for_node(schema_node_packages, children[1], package);
            return resolve_text(key_package,
                                NameRef{schema.nodes[children[0]].info.type_name.index,
                                        schema.nodes[children[0]].info.type_name.number}) ==
                       resolve_text(package, tag.legacy_inner_type) &&
                   resolve_text(value_package,
                                NameRef{schema.nodes[children[1]].info.type_name.index,
                                        schema.nodes[children[1]].info.type_name.number}) ==
                       resolve_text(package, tag.legacy_value_type);
        }
        if (tag.has_legacy_inner_type) {
            const Package& child_package =
                schema_detail::schema_package_for_node(schema_node_packages, children[0], package);
            return resolve_text(child_package,
                                NameRef{schema.nodes[children[0]].info.type_name.index,
                                        schema.nodes[children[0]].info.type_name.number}) ==
                   resolve_text(package, tag.legacy_inner_type);
        }
        return true;
    }
    return false;
}

TypeNameNode schema_type_node(const Package& package, const schema_detail::SchemaNodeView& schema,
                              const std::vector<const Package*>* schema_node_packages,
                              std::uint32_t node_index, std::size_t depth) {
    TypeNameNode node;
    if (node_index >= schema.nodes.size() || depth > GMaxSchemaMatchDepth) {
        return node;
    }
    const Package& node_package =
        schema_detail::schema_package_for_node(schema_node_packages, node_index, package);
    node.name = NameRef{schema.nodes[node_index].info.type_name.index,
                        schema.nodes[node_index].info.type_name.number};
    node.name_text = resolve_text(node_package, node.name);
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    node.inner_count = static_cast<std::int32_t>(children.size());
    node.children.reserve(children.size());
    for (std::uint32_t child : children) {
        node.children.push_back(
            schema_type_node(package, schema, schema_node_packages, child, depth + 1U));
    }
    return node;
}

ValueResult<DecodedPropertyValue>
decode_default_value(const Package& package, std::span<const std::uint8_t> default_value_bytes,
                     const schema_detail::SchemaNodeView* schema,
                     const std::vector<const Package*>* schema_node_packages,
                     std::uint32_t schema_node_index, bool has_schema_node, const NameRef& name,
                     const NameRef& root_type) {
    TaggedPropertyTag tag;
    tag.name = name;
    tag.modern = true;
    tag.size = static_cast<std::int32_t>(default_value_bytes.size());
    tag.value_size = default_value_bytes.size();
    tag.has_value_bytes = true;
    TypeNameNode root;
    root.name = root_type;
    root.name_text = resolve_text(package, root_type);
    if (has_schema_node && schema != nullptr) {
        root = schema_type_node(package, *schema, schema_node_packages, schema_node_index, 0U);
        if (schema_node_index < schema->nodes.size()) {
            const Package& node_package = schema_detail::schema_package_for_node(
                schema_node_packages, schema_node_index, package);
            tag.name = NameRef{schema->nodes[schema_node_index].info.name.index,
                               schema->nodes[schema_node_index].info.name.number};
            tag.name_text = node_package.names.resolve_utf8(tag.name).value_or("");
        }
    } else {
        tag.name_text = resolve_text(package, name);
    }
    root.inner_count = static_cast<std::int32_t>(root.children.size());
    tag.root_type_name = root.name_text;
    tag.type_tree.push_back(std::move(root));
    std::span<const std::uint8_t> bytes = default_value_bytes;
    if (tag.root_type_name == "BoolProperty") {
        if (default_value_bytes.empty()) {
            tag.bool_true = false;
        } else if (default_value_bytes.size() == 1U && default_value_bytes[0] <= 1U) {
            tag.bool_true = default_value_bytes[0] != 0U;
        } else {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument,
                           "BoolProperty default value must be empty or one 0/1 byte", GSection));
        }
        bytes = {};
    }
    ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, bytes, package.limits);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    return std::move(*decoded);
}

ValueResult<PropertyDeltaResult> resolve_property_delta(
    const Package& source, std::uint32_t export_index, const schema_detail::SchemaNodeView& schema,
    const PropertyDeltaContext& context, const PropertyDeltaInternalOptions& options) {
    if (export_index >= source.exports.entries().size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const std::uint32_t save_context_flags = context.save_context_flags;
    const PropertyDeltaFlagPolicy* flag_policy = context.flag_policy;
    PropertyDeltaResult result;
    result.summary.field_count = static_cast<std::uint32_t>(context.fields.size());
    result.summary.export_index = export_index;
    result.filter_summary.save_context_flags = save_context_flags;
    result.fields.resize(context.fields.size());
    result.values.resize(context.fields.size());
    if (options.matched_tag_bytes != nullptr) {
        options.matched_tag_bytes->assign(context.fields.size(), std::nullopt);
    }
    std::vector<std::uint8_t> policy_filtered(context.fields.size(), 0U);
    for (std::size_t index = 0U; index < context.fields.size(); ++index) {
        PropertyDeltaFieldResult& out = result.fields[index];
        out.field_index = static_cast<std::uint32_t>(index);
        out.tag_ordinal = GNoTag;
        out.schema_node_index = GNoSchemaNode;
        const PropertyDeltaField& field = context.fields[index];
        if ((field.flags & GDeltaFieldHasSchemaNode) != 0U) {
            const SchemaNodeRecord& node = schema.nodes[field.schema_node_index];
            out.schema_node_index = field.schema_node_index;
            out.name = {node.info.name.index, node.info.name.number};
            out.root_type = {node.info.type_name.index, node.info.type_name.number};
            out.array_index =
                (field.flags & GDeltaFieldHasArrayIndex) != 0U ? field.array_index : 0;
            out.has_schema_identity = true;
        } else {
            if ((field.flags & GDeltaFieldHasName) != 0U) {
                out.name = field.name;
            }
            if ((field.flags & GDeltaFieldHasRootType) != 0U) {
                out.root_type = field.root_type;
            }
            out.array_index =
                (field.flags & GDeltaFieldHasArrayIndex) != 0U ? field.array_index : 0;
        }
        if ((field.flags & GDeltaFieldHasPropertyGuid) != 0U) {
            out.has_property_guid = true;
            std::memcpy(out.property_guid.data(), field.property_guid.data(),
                        out.property_guid.size());
        }
        std::uint32_t classification = field.save_property_flags;
        if (flag_policy != nullptr && !schema.nodes.empty() &&
            (field.flags & GDeltaFieldHasSchemaNode) != 0U) {
            const std::uint64_t raw = schema.nodes[field.schema_node_index].info.property_flags;
            const auto mask = [&](std::uint64_t bits, std::uint32_t category) {
                if ((raw & bits) != 0U) {
                    classification |= category;
                }
            };
            mask(flag_policy->transient_mask, GDeltaSavePropertyTransient);
            mask(flag_policy->duplicate_transient_mask, GDeltaSavePropertyDuplicateTransient);
            mask(flag_policy->non_pie_duplicate_transient_mask,
                 GDeltaSavePropertyNonPieDuplicateTransient);
            mask(flag_policy->deprecated_mask, GDeltaSavePropertyDeprecated);
            mask(flag_policy->non_transactional_mask, GDeltaSavePropertyNonTransactional);
            mask(flag_policy->development_asset_mask, GDeltaSavePropertyDevelopmentAsset);
            mask(flag_policy->skip_serialization_mask, GDeltaSavePropertySkipSerialization);
            mask(flag_policy->editor_only_mask, GDeltaSavePropertyEditorOnly);
        }
        if (classification != 0U) {
            ++result.filter_summary.classified_count;
        }
        const auto mark = [&](std::uint32_t category, std::uint32_t flag,
                              std::uint32_t PropertyDeltaFilterSummary::* counter) {
            if ((classification & category) != 0U) {
                out.flags |= flag;
                ++(result.filter_summary.*counter);
            }
        };
        mark(GDeltaSavePropertyTransient, GDeltaResultClassifiedTransient,
             &PropertyDeltaFilterSummary::transient_count);
        mark(GDeltaSavePropertyDuplicateTransient, GDeltaResultClassifiedDuplicateTransient,
             &PropertyDeltaFilterSummary::duplicate_transient_count);
        mark(GDeltaSavePropertyNonPieDuplicateTransient,
             GDeltaResultClassifiedNonPieDuplicateTransient,
             &PropertyDeltaFilterSummary::non_pie_duplicate_transient_count);
        mark(GDeltaSavePropertyDeprecated, GDeltaResultClassifiedDeprecated,
             &PropertyDeltaFilterSummary::deprecated_count);
        mark(GDeltaSavePropertyNonTransactional, GDeltaResultClassifiedNonTransactional,
             &PropertyDeltaFilterSummary::non_transactional_count);
        mark(GDeltaSavePropertyDevelopmentAsset, GDeltaResultClassifiedDevelopmentAsset,
             &PropertyDeltaFilterSummary::development_asset_count);
        mark(GDeltaSavePropertySkipSerialization, GDeltaResultClassifiedSkipSerialization,
             &PropertyDeltaFilterSummary::skip_serialization_count);
        mark(GDeltaSavePropertyEditorOnly, GDeltaResultClassifiedEditorOnly,
             &PropertyDeltaFilterSummary::editor_only_count);
        const bool filter = (save_context_flags & GDeltaSaveContextFilter) != 0U;
        const bool duplicate = (save_context_flags & GDeltaSaveContextDuplicateArchive) != 0U;
        const bool pie = (save_context_flags & GDeltaSaveContextDuplicateForPie) != 0U;
        const bool defaults = (save_context_flags & GDeltaSaveContextSerializingDefaults) != 0U;
        const bool editor = (save_context_flags & GDeltaSaveContextEditorOnlyFiltering) != 0U;
        const bool filtered =
            filter &&
            (((classification & GDeltaSavePropertyTransient) != 0U && !defaults) ||
             ((classification & GDeltaSavePropertyDuplicateTransient) != 0U && duplicate) ||
             ((classification & GDeltaSavePropertyNonPieDuplicateTransient) != 0U && duplicate &&
              !pie) ||
             ((classification & GDeltaSavePropertyEditorOnly) != 0U && editor));
        if (filtered) {
            out.flags |= GDeltaResultFiltered;
            policy_filtered[index] = 1U;
            ++result.filter_summary.filtered_count;
        }
    }

    const bool empty_script_range =
        source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) &&
        source.exports.entries()[export_index].has_script_offsets &&
        source.exports.entries()[export_index].script_serialization_start_offset == 0 &&
        source.exports.entries()[export_index].script_serialization_end_offset == 0;
    ValueResult<ObjectPayloadSnapshot> frame = decode_object_payload(source, export_index);
    bool has_script = false;
    if (frame) {
        has_script = frame->info.has_script_block;
    } else if (empty_script_range &&
               frame.error().category == ErrorCategory::unsupported_operation) {
        has_script = false;
    } else {
        return std::unexpected(frame.error());
    }
    result.summary.has_script_block = has_script;
    std::vector<TaggedPropertyTag> tags;
    std::vector<const std::uint8_t*> tag_values;
    std::vector<std::size_t> tag_value_sizes;
    std::span<const std::uint8_t> payload;
    std::span<const std::uint8_t> script;
    if (has_script) {
        if (!source.get_export_payload(export_index, payload) ||
            frame->info.script_offset > payload.size() ||
            frame->info.script_size > payload.size() - frame->info.script_offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Export payload is unavailable for script range",
                                              GSection));
        }
        const std::uint64_t script_offset = frame->info.script_offset;
        script = payload.subspan(static_cast<std::size_t>(script_offset),
                                 static_cast<std::size_t>(frame->info.script_size));
        const VersionView versions(source.summary.versions, source.summary.custom_versions);
        Diagnostics diagnostics;
        ValueResult<TaggedPropertyStream> parsed =
            parse_tagged_property_stream(script, true, versions, source.names, source.limits,
                                         diagnostics, source.byte_swapped, false);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        if (parsed->consumed_size != script.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Script stream does not end at None", GSection));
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

    /** Matches tag identity, GUID, schema type tree and root type. */
    const auto tag_matches_identity = [&](std::uint32_t field_index,
                                          const TaggedPropertyTag& tag) -> bool {
        const PropertyDeltaField& field = context.fields[field_index];
        bool matched = false;
        bool guid_match = false;
        if ((field.flags & GDeltaFieldHasPropertyGuid) != 0U && tag.has_property_guid) {
            std::uint8_t bytes[16] = {};
            copy_guid(tag.property_guid, bytes);
            if (std::memcmp(bytes, field.property_guid.data(), sizeof(bytes)) == 0) {
                guid_match = true;
                matched = true;
            }
        }
        if (!guid_match) {
            if ((field.flags & GDeltaFieldHasSchemaNode) != 0U) {
                const SchemaNodeRecord& node = schema.nodes[field.schema_node_index];
                const Package& node_package = schema_detail::schema_package_for_node(
                    options.schema_node_packages, field.schema_node_index, source);
                const NameRef node_name{node.info.name.index, node.info.name.number};
                if (!schema_detail::name_refs_match(node_package, node_name, source, tag.name)) {
                    return false;
                }
                if (!match_schema_tree(source, schema, options.schema_node_packages,
                                       field.schema_node_index, tag)) {
                    return false;
                }
                matched = true;
            } else if ((field.flags & GDeltaFieldHasName) != 0U) {
                if (tag.name.index != field.name.index || tag.name.number != field.name.number) {
                    return false;
                }
                matched = true;
            } else {
                return false;
            }
        } else if ((field.flags & GDeltaFieldHasSchemaNode) != 0U &&
                   !match_schema_tree(source, schema, options.schema_node_packages,
                                      field.schema_node_index, tag)) {
            return false;
        }
        if (!matched) {
            return false;
        }
        if ((field.flags & GDeltaFieldHasRootType) != 0U &&
            (field.flags & GDeltaFieldHasSchemaNode) == 0U) {
            const NameRef root = tag_root_type(tag);
            if (root.index != field.root_type.index || root.number != field.root_type.number) {
                return false;
            }
        }
        return true;
    };
    /** Matches a tag to a field, excluding filtered fields unless allowed. */
    const auto field_matches_tag = [&](std::uint32_t field_index, const TaggedPropertyTag& tag,
                                       bool allow_filtered) -> bool {
        if (!allow_filtered && policy_filtered[field_index] != 0U) {
            return false;
        }
        if (!tag_matches_identity(field_index, tag)) {
            return false;
        }
        const PropertyDeltaField& field = context.fields[field_index];
        if ((field.flags & GDeltaFieldHasArrayIndex) != 0U) {
            const std::int32_t effective = tag.has_array_index ? tag.array_index : 0;
            if (effective != field.array_index) {
                return false;
            }
        }
        return true;
    };

    /** Rejects tag ArrayIndex outside the resolved schema field ArrayDim. */
    for (const TaggedPropertyTag& tag : tags) {
        for (std::uint32_t field_index = 0U;
             field_index < static_cast<std::uint32_t>(context.fields.size()); ++field_index) {
            const PropertyDeltaField& field = context.fields[field_index];
            if (policy_filtered[field_index] != 0U ||
                (field.flags & GDeltaFieldHasSchemaNode) == 0U ||
                !tag_matches_identity(field_index, tag)) {
                continue;
            }
            const std::int32_t array_dim = schema.nodes[field.schema_node_index].info.array_dim;
            const std::int32_t effective = tag.has_array_index ? tag.array_index : 0;
            if (array_dim > 0 && (effective < 0 || effective >= array_dim)) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_property,
                    "Property ArrayIndex is outside the resolved schema ArrayDim", GSection));
            }
        }
    }

    /* Mark fields matched by any multi-field tag as ambiguous before
     * assigning values so results do not depend on tag order. */
    for (std::size_t tag_index = 0U; tag_index < tags.size(); ++tag_index) {
        std::uint32_t first_match = GNoTag;
        for (std::uint32_t field_index = 0U;
             field_index < static_cast<std::uint32_t>(context.fields.size()); ++field_index) {
            if (!field_matches_tag(field_index, tags[tag_index], false)) {
                continue;
            }
            if (first_match == GNoTag) {
                first_match = field_index;
                continue;
            }
            if ((result.fields[first_match].flags & GDeltaResultAmbiguous) == 0U) {
                result.fields[first_match].flags |= GDeltaResultAmbiguous;
                ++result.summary.ambiguous_count;
            }
            if ((result.fields[field_index].flags & GDeltaResultAmbiguous) == 0U) {
                result.fields[field_index].flags |= GDeltaResultAmbiguous;
                ++result.summary.ambiguous_count;
            }
        }
    }
    /** Reports tags that match filtered candidates without binding them. */
    for (const TaggedPropertyTag& tag : tags) {
        for (std::uint32_t field_index = 0U;
             field_index < static_cast<std::uint32_t>(context.fields.size()); ++field_index) {
            if (policy_filtered[field_index] == 0U || !field_matches_tag(field_index, tag, true)) {
                continue;
            }
            PropertyDeltaFieldResult& field_result = result.fields[field_index];
            if ((field_result.flags & GDeltaResultFilteredTagPresent) == 0U) {
                field_result.flags |= GDeltaResultFilteredTagPresent;
                ++result.filter_summary.filtered_tag_present_count;
            }
        }
    }
    for (std::size_t tag_index = 0U; tag_index < tags.size(); ++tag_index) {
        std::uint32_t field_index = GNoTag;
        bool multiple = false;
        for (std::uint32_t candidate = 0U;
             candidate < static_cast<std::uint32_t>(context.fields.size()); ++candidate) {
            if (!field_matches_tag(candidate, tags[tag_index], false)) {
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
            ++result.summary.unmatched_tag_count;
            continue;
        }
        if (multiple) {
            continue;
        }
        PropertyDeltaFieldResult& field_result = result.fields[field_index];
        if ((field_result.flags & GDeltaResultAmbiguous) != 0U) {
            continue;
        }
        if (field_result.tag_ordinal != GNoTag) {
            ++field_result.matched_tag_count;
            if ((field_result.flags & GDeltaResultDuplicateTags) == 0U) {
                field_result.flags |= GDeltaResultDuplicateTags;
                ++result.summary.duplicate_tag_count;
            }
            continue;
        }
        field_result.tag_ordinal = static_cast<std::uint32_t>(tag_index);
        field_result.matched_tag_count = 1U;
        const TaggedPropertyTag& tag = tags[tag_index];
        const PropertyDeltaField& field = context.fields[field_index];
        field_result.has_tag_identity = true;
        field_result.tag_name = tag.name;
        field_result.tag_root_type = tag_root_type(tag);
        field_result.tag_array_index = tag.has_array_index ? tag.array_index : 0;
        field_result.tag_has_array_index = tag.has_array_index;
        if ((field.flags & GDeltaFieldHasArrayIndex) == 0U) {
            field_result.array_index = tag.has_array_index ? tag.array_index : 0;
        }
        field_result.tag_has_property_guid = tag.has_property_guid;
        if (tag.has_property_guid) {
            std::uint8_t tag_guid[16] = {};
            copy_guid(tag.property_guid, tag_guid);
            std::memcpy(field_result.tag_property_guid.data(), tag_guid, sizeof(tag_guid));
        }
        if (tag.has_property_guid && (field.flags & GDeltaFieldHasPropertyGuid) != 0U) {
            std::uint8_t bytes[16] = {};
            copy_guid(tag.property_guid, bytes);
            bool has_effective_name = false;
            bool name_matches = false;
            if ((field.flags & GDeltaFieldHasName) != 0U) {
                has_effective_name = true;
                name_matches =
                    tag.name.index == field.name.index && tag.name.number == field.name.number;
            } else if ((field.flags & GDeltaFieldHasSchemaNode) != 0U) {
                const SchemaNodeRecord& node = schema.nodes[field.schema_node_index];
                const NameRef effective_name{node.info.name.index, node.info.name.number};
                const Package& node_package = schema_detail::schema_package_for_node(
                    options.schema_node_packages, field.schema_node_index, source);
                has_effective_name = true;
                name_matches =
                    schema_detail::name_refs_match(node_package, effective_name, source, tag.name);
            }
            if (std::memcmp(bytes, field.property_guid.data(), sizeof(bytes)) == 0 &&
                has_effective_name && !name_matches) {
                field_result.flags |= GDeltaResultGuidRedirected;
                ++result.summary.guid_redirected_count;
            }
        }
        if (tag.skipped_serialize) {
            field_result.flags |= GDeltaResultSkippedSerialize;
            ++result.summary.skipped_tag_count;
            if ((field.flags & GDeltaFieldHasDefaultValue) == 0U) {
                if (options.allow_skipped_without_default) {
                    continue;
                }
                return std::unexpected(make_error(
                    ErrorCategory::schema_unresolved,
                    "SkippedSerialize tag requires a caller-provided default value", GSection));
            }
            ValueResult<DecodedPropertyValue> default_value = decode_default_value(
                source, field.default_value, &schema, options.schema_node_packages,
                field_result.schema_node_index, (field.flags & GDeltaFieldHasSchemaNode) != 0U,
                field_result.name, field_result.root_type);
            if (!default_value) {
                return std::unexpected(default_value.error());
            }
            result.values[field_index].emplace(std::move(*default_value));
            field_result.flags |= GDeltaResultDefaultReconstructed;
            field_result.has_value = true;
            ++result.summary.reconstructed_default_count;
            continue;
        }
        if (tag_values[tag_index] == nullptr && tag.has_value_bytes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Matched tag value region is out of bounds",
                                              GSection));
        }
        std::span<const std::uint8_t> value_bytes;
        if (tag_values[tag_index] != nullptr && tag_value_sizes[tag_index] != 0U) {
            value_bytes =
                std::span<const std::uint8_t>(tag_values[tag_index], tag_value_sizes[tag_index]);
        }
        ValueResult<DecodedPropertyValue> decoded =
            decode_tagged_property_value(source, tag, value_bytes, source.limits);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        result.values[field_index].emplace(std::move(*decoded));
        field_result.has_value = true;
        field_result.flags |= GDeltaResultPresent;
        ++result.summary.present_count;
        if (options.matched_tag_bytes != nullptr) {
            std::vector<std::uint8_t> bytes;
            if (tag.root_type_name == "BoolProperty") {
                bytes.push_back(tag.bool_true ? 1U : 0U);
            } else if (tag_values[tag_index] != nullptr && tag_value_sizes[tag_index] != 0U) {
                bytes.assign(tag_values[tag_index],
                             tag_values[tag_index] + tag_value_sizes[tag_index]);
            }
            (*options.matched_tag_bytes)[field_index] = std::move(bytes);
        }
    }
    for (std::uint32_t field_index = 0U;
         field_index < static_cast<std::uint32_t>(context.fields.size()); ++field_index) {
        PropertyDeltaFieldResult& field_result = result.fields[field_index];
        if ((field_result.flags & (GDeltaResultPresent | GDeltaResultAmbiguous)) != 0U ||
            field_result.tag_ordinal != GNoTag) {
            continue;
        }
        const PropertyDeltaField& field = context.fields[field_index];
        if ((field.flags & GDeltaFieldHasDefaultValue) != 0U) {
            ValueResult<DecodedPropertyValue> default_value = decode_default_value(
                source, field.default_value, &schema, options.schema_node_packages,
                field_result.schema_node_index, (field.flags & GDeltaFieldHasSchemaNode) != 0U,
                field_result.name, field_result.root_type);
            if (!default_value) {
                return std::unexpected(default_value.error());
            }
            result.values[field_index].emplace(std::move(*default_value));
            field_result.flags |= GDeltaResultDefaultReconstructed;
            field_result.has_value = true;
            ++result.summary.reconstructed_default_count;
        } else if ((field_result.flags & GDeltaResultFiltered) != 0U) {
            continue;
        } else {
            field_result.flags |= GDeltaResultUnresolved;
            ++result.summary.unresolved_count;
        }
    }
    return result;
}

} // namespace libuasset::property_delta_detail
