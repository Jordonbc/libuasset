#include <libuasset/advanced/property/property_delta.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "schema/schema_node_view.h"

#include "objects/object_payload.h"
#include "property/properties.h"
#include "property/property_delta_internal.h"
#include "property/property_delta_result.h"
#include "property/property_values.h"
#include "property/values_internal.h"

uasset_property_delta_result::~uasset_property_delta_result() {
    for (uasset_property_value* value : values) {
        delete value;
    }
}

namespace {

constexpr const char* GSection = "property-delta";
constexpr std::uint32_t GNoTag = UINT32_MAX;
constexpr std::uint32_t GNoSchemaNode = UASSET_SCHEMA_NO_INDEX;
constexpr std::uint32_t GFieldAllFlags =
    UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE |
    UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID | UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX |
    UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE | UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE;
constexpr std::uint32_t GSaveContextAllFlags =
    UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER | UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE |
    UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE |
    UASSET_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING |
    UASSET_PROPERTY_DELTA_SAVE_CONTEXT_SERIALIZING_DEFAULTS;
constexpr std::uint32_t GSavePropertyAllFlags =
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED | UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY;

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
using libuasset::property_delta_detail::copy_guid;
using libuasset::property_delta_detail::decode_default_value;
using libuasset::property_delta_detail::from_public;
using libuasset::property_delta_detail::match_schema_tree;
using libuasset::property_delta_detail::public_name;
using libuasset::property_delta_detail::tag_root_type;
using libuasset::schema_detail::SchemaNodeView;

} // namespace

namespace libuasset::property_delta_detail {

uasset_status resolve_property_delta_internal(const Package& source, uint32_t export_index,
                                          const uasset_schema_list* schema,
                                          const uasset_property_delta_context* context,
                                          const PropertyDeltaInternalOptions& options,
                                          uasset_property_delta_result** out_result, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const SchemaNodeView schema_view{schema == nullptr ? std::span<const SchemaNodeRecord>{} : std::span<const SchemaNodeRecord>(schema->nodes)};
if (context == nullptr || out_result == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Context and output are required", GSection);
            }
            if (context->struct_size != sizeof(*context)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid delta context structure", GSection);
            }
            if (context->field_count != 0U && context->fields == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid delta context structure", GSection);
            }
            if (context->reserved0 != 0U ||
                (context->save_context_flags & ~GSaveContextAllFlags) != 0U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid delta save-context flags", GSection);
            }
            const std::uint32_t save_context_flags = context->save_context_flags;
            if ((save_context_flags & UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE) != 0U &&
                (save_context_flags & UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE) == 0U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "PIE duplication requires the duplication archive context",
                                    GSection);
            }
            const uasset_property_delta_flag_policy* flag_policy = context->flag_policy;
            if (flag_policy != nullptr && (flag_policy->struct_size != sizeof(*flag_policy) ||
                                           flag_policy->reserved0 != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid delta flag policy structure", GSection);
            }
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            for (std::uint32_t index = 0U; index < context->field_count; ++index) {
                const uasset_property_delta_field& field = context->fields[index];
                if (field.struct_size != sizeof(field) || (field.flags & ~GFieldAllFlags) != 0U ||
                    (field.flags & (UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE |
                                    UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID)) == 0U ||
                    ((field.flags & UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE) != 0U &&
                     field.default_value == nullptr && field.default_value_size != 0U)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Invalid delta field record", GSection);
                }
                if (field.reserved0 != 0U ||
                    (field.save_property_flags & ~GSavePropertyAllFlags) != 0U) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Invalid delta field save classification", GSection);
                }
                if ((field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U &&
                    (schema == nullptr || field.schema_node_index >= schema_view.nodes.size() ||
                     schema_view.nodes[field.schema_node_index].info.kind !=
                         static_cast<std::uint32_t>(UASSET_SCHEMA_FIELD))) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Delta field schema node is invalid", GSection);
                }
            }
            std::unique_ptr<uasset_property_delta_result> result =
                std::make_unique<uasset_property_delta_result>();
            result->summary.struct_size = sizeof(result->summary);
            result->summary.field_count = context->field_count;
            result->summary.export_index = export_index;
            result->filter_summary.struct_size = sizeof(result->filter_summary);
            result->filter_summary.save_context_flags = save_context_flags;
            result->fields.resize(context->field_count);
            result->values.assign(context->field_count, nullptr);
            if (options.matched_tag_bytes != nullptr) {
                options.matched_tag_bytes->assign(context->field_count, std::nullopt);
            }
            std::vector<std::uint8_t> policy_filtered(context->field_count, 0U);
            for (std::uint32_t index = 0U; index < context->field_count; ++index) {
                uasset_property_delta_field_result& out = result->fields[index];
                out.struct_size = sizeof(out);
                out.field_index = index;
                out.tag_ordinal = GNoTag;
                out.schema_node_index = GNoSchemaNode;
                const uasset_property_delta_field& field = context->fields[index];
                if ((field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U) {
                    const SchemaNodeRecord& node = schema_view.nodes[field.schema_node_index];
                    out.schema_node_index = field.schema_node_index;
                    out.name = node.info.name;
                    out.root_type = node.info.type_name;
                    out.array_index = (field.flags & UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX) != 0U
                                          ? field.array_index
                                          : 0;
                    out.has_schema_identity = 1U;
                } else {
                    if ((field.flags & UASSET_PROPERTY_DELTA_HAS_NAME) != 0U) {
                        out.name = field.name;
                    }
                    if ((field.flags & UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE) != 0U) {
                        out.root_type = field.root_type;
                    }
                    out.array_index = (field.flags & UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX) != 0U
                                          ? field.array_index
                                          : 0;
                }
                if ((field.flags & UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID) != 0U) {
                    out.has_property_guid = 1U;
                    std::memcpy(out.property_guid, field.property_guid, sizeof(out.property_guid));
                }
                std::uint32_t classification = field.save_property_flags;
                if (flag_policy != nullptr && schema != nullptr &&
                    (field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U) {
                    const std::uint64_t raw =
                        schema_view.nodes[field.schema_node_index].info.property_flags;
                    const auto mask = [&](std::uint64_t bits, std::uint32_t category) {
                        if ((raw & bits) != 0U) {
                            classification |= category;
                        }
                    };
                    mask(flag_policy->transient_mask, UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT);
                    mask(flag_policy->duplicate_transient_mask,
                         UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT);
                    mask(flag_policy->non_pie_duplicate_transient_mask,
                         UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT);
                    mask(flag_policy->deprecated_mask, UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED);
                    mask(flag_policy->non_transactional_mask,
                         UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL);
                    mask(flag_policy->development_asset_mask,
                         UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET);
                    mask(flag_policy->skip_serialization_mask,
                         UASSET_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION);
                    mask(flag_policy->editor_only_mask,
                         UASSET_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY);
                }
                if (classification != 0U) {
                    ++result->filter_summary.classified_count;
                }
                const auto mark = [&](std::uint32_t category, std::uint32_t flag,
                                      std::uint32_t uasset_property_delta_filter_summary::* counter) {
                    if ((classification & category) != 0U) {
                        out.flags |= flag;
                        ++(result->filter_summary.*counter);
                    }
                };
                mark(UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT,
                     UASSET_PROPERTY_DELTA_CLASSIFIED_TRANSIENT,
                     &uasset_property_delta_filter_summary::transient_count);
                mark(UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT,
                     UASSET_PROPERTY_DELTA_CLASSIFIED_DUPLICATE_TRANSIENT,
                     &uasset_property_delta_filter_summary::duplicate_transient_count);
                mark(UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT,
                     UASSET_PROPERTY_DELTA_CLASSIFIED_NON_PIE_DUPLICATE_TRANSIENT,
                     &uasset_property_delta_filter_summary::non_pie_duplicate_transient_count);
                mark(UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED,
                     UASSET_PROPERTY_DELTA_CLASSIFIED_DEPRECATED,
                     &uasset_property_delta_filter_summary::deprecated_count);
                mark(UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL,
                     UASSET_PROPERTY_DELTA_CLASSIFIED_NON_TRANSACTIONAL,
                     &uasset_property_delta_filter_summary::non_transactional_count);
                mark(UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET,
                     UASSET_PROPERTY_DELTA_CLASSIFIED_DEVELOPMENT_ASSET,
                     &uasset_property_delta_filter_summary::development_asset_count);
                mark(UASSET_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION,
                     UASSET_PROPERTY_DELTA_CLASSIFIED_SKIP_SERIALIZATION,
                     &uasset_property_delta_filter_summary::skip_serialization_count);
                mark(UASSET_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY,
                     UASSET_PROPERTY_DELTA_CLASSIFIED_EDITOR_ONLY,
                     &uasset_property_delta_filter_summary::editor_only_count);
                const bool filter =
                    (save_context_flags & UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER) != 0U;
                const bool duplicate =
                    (save_context_flags & UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE) != 0U;
                const bool pie =
                    (save_context_flags & UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE) != 0U;
                const bool defaults = (save_context_flags &
                                       UASSET_PROPERTY_DELTA_SAVE_CONTEXT_SERIALIZING_DEFAULTS) != 0U;
                const bool editor = (save_context_flags &
                                     UASSET_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING) != 0U;
                const bool filtered =
                    filter &&
                    (((classification & UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT) != 0U &&
                      !defaults) ||
                     ((classification & UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT) !=
                          0U &&
                      duplicate) ||
                     ((classification &
                       UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT) != 0U &&
                      duplicate && !pie) ||
                     ((classification & UASSET_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY) != 0U &&
                      editor));
                if (filtered) {
                    out.flags |= UASSET_PROPERTY_DELTA_FILTERED;
                    policy_filtered[index] = 1U;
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
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Export payload is unavailable for script range", GSection);
                }
                script_offset = frame->info.script_offset;
                script = payload.subspan(static_cast<std::size_t>(script_offset),
                                         static_cast<std::size_t>(frame->info.script_size));
                const libuasset::VersionView versions(source.summary.versions,
                                                      source.summary.custom_versions);
                libuasset::Diagnostics diagnostics;
                ValueResult<libuasset::TaggedPropertyStream> parsed =
                    libuasset::parse_tagged_property_stream(script, true, versions, source.names,
                                                            source.limits, diagnostics,
                                                            source.byte_swapped, false);
                if (!parsed) {
                    return set_error(error, parsed.error());
                }
                if (parsed->consumed_size != script.size()) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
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

            /** Matches tag identity, GUID, schema type tree and root type. */
            const auto tag_matches_identity = [&](std::uint32_t field_index,
                                                  const TaggedPropertyTag& tag) -> bool {
                const uasset_property_delta_field& field = context->fields[field_index];
                bool matched = false;
                bool guid_match = false;
                if ((field.flags & UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID) != 0U &&
                    tag.has_property_guid) {
                    std::uint8_t bytes[16] = {};
                    copy_guid(tag.property_guid, bytes);
                    if (std::memcmp(bytes, field.property_guid, sizeof(bytes)) == 0) {
                        guid_match = true;
                        matched = true;
                    }
                }
                if (!guid_match) {
                    if ((field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U) {
                        const SchemaNodeRecord& node = schema_view.nodes[field.schema_node_index];
                        const Package& node_package =
                            libuasset::schema_detail::schema_package_for_node(
                                options.schema_node_packages, field.schema_node_index, source);
                        if (!libuasset::schema_detail::name_refs_match(
                                node_package, from_public(node.info.name), source, tag.name)) {
                            return false;
                        }
                        if (!match_schema_tree(source, schema_view, options.schema_node_packages,
                                               field.schema_node_index, tag)) {
                            return false;
                        }
                        matched = true;
                    } else if ((field.flags & UASSET_PROPERTY_DELTA_HAS_NAME) != 0U) {
                        if (tag.name.index != field.name.index ||
                            tag.name.number != field.name.number) {
                            return false;
                        }
                        matched = true;
                    } else {
                        return false;
                    }
                } else if ((field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U &&
                           !match_schema_tree(source, schema_view, options.schema_node_packages,
                                              field.schema_node_index, tag)) {
                    return false;
                }
                if (!matched) {
                    return false;
                }
                if ((field.flags & UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE) != 0U &&
                    (field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) == 0U) {
                    const NameRef root = tag_root_type(tag);
                    if (root.index != field.root_type.index ||
                        root.number != field.root_type.number) {
                        return false;
                    }
                }
                return true;
            };
            /** Matches a tag to a field, excluding filtered fields unless allowed. */
            const auto field_matches_tag = [&](std::uint32_t field_index,
                                               const TaggedPropertyTag& tag,
                                               bool allow_filtered) -> bool {
                if (!allow_filtered && policy_filtered[field_index] != 0U) {
                    return false;
                }
                if (!tag_matches_identity(field_index, tag)) {
                    return false;
                }
                const uasset_property_delta_field& field = context->fields[field_index];
                if ((field.flags & UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX) != 0U) {
                    const std::int32_t effective = tag.has_array_index ? tag.array_index : 0;
                    if (effective != field.array_index) {
                        return false;
                    }
                }
                return true;
            };

            /** Rejects tag ArrayIndex outside the resolved schema field ArrayDim. */
            for (const TaggedPropertyTag& tag : tags) {
                for (std::uint32_t field_index = 0U; field_index < context->field_count;
                     ++field_index) {
                    const uasset_property_delta_field& field = context->fields[field_index];
                    if (policy_filtered[field_index] != 0U ||
                        (field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) == 0U ||
                        !tag_matches_identity(field_index, tag)) {
                        continue;
                    }
                    const std::int32_t array_dim =
                        schema_view.nodes[field.schema_node_index].info.array_dim;
                    const std::int32_t effective = tag.has_array_index ? tag.array_index : 0;
                    if (array_dim > 0 && (effective < 0 || effective >= array_dim)) {
                        return tagged_error(
                            error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Property ArrayIndex is outside the resolved schema ArrayDim",
                            GSection);
                    }
                }
            }

            /* Mark fields matched by any multi-field tag as ambiguous before
             * assigning values so results do not depend on tag order. */
            for (std::size_t tag_index = 0U; tag_index < tags.size(); ++tag_index) {
                std::uint32_t first_match = GNoTag;
                for (std::uint32_t field_index = 0U; field_index < context->field_count;
                     ++field_index) {
                    if (!field_matches_tag(field_index, tags[tag_index], false)) {
                        continue;
                    }
                    if (first_match == GNoTag) {
                        first_match = field_index;
                        continue;
                    }
                    if ((result->fields[first_match].flags & UASSET_PROPERTY_DELTA_AMBIGUOUS) == 0U) {
                        result->fields[first_match].flags |= UASSET_PROPERTY_DELTA_AMBIGUOUS;
                        ++result->summary.ambiguous_count;
                    }
                    if ((result->fields[field_index].flags & UASSET_PROPERTY_DELTA_AMBIGUOUS) == 0U) {
                        result->fields[field_index].flags |= UASSET_PROPERTY_DELTA_AMBIGUOUS;
                        ++result->summary.ambiguous_count;
                    }
                }
            }
            /** Reports tags that match filtered candidates without binding them. */
            for (const TaggedPropertyTag& tag : tags) {
                for (std::uint32_t field_index = 0U; field_index < context->field_count;
                     ++field_index) {
                    if (policy_filtered[field_index] == 0U ||
                        !field_matches_tag(field_index, tag, true)) {
                        continue;
                    }
                    uasset_property_delta_field_result& field_result = result->fields[field_index];
                    if ((field_result.flags & UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT) == 0U) {
                        field_result.flags |= UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT;
                        ++result->filter_summary.filtered_tag_present_count;
                    }
                }
            }
            for (std::size_t tag_index = 0U; tag_index < tags.size(); ++tag_index) {
                std::uint32_t field_index = GNoTag;
                bool multiple = false;
                for (std::uint32_t candidate = 0U; candidate < context->field_count; ++candidate) {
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
                    ++result->summary.unmatched_tag_count;
                    continue;
                }
                if (multiple) {
                    continue;
                }
                uasset_property_delta_field_result& field_result = result->fields[field_index];
                if ((field_result.flags & UASSET_PROPERTY_DELTA_AMBIGUOUS) != 0U) {
                    continue;
                }
                if (field_result.tag_ordinal != GNoTag) {
                    ++field_result.matched_tag_count;
                    if ((field_result.flags & UASSET_PROPERTY_DELTA_DUPLICATE_TAGS) == 0U) {
                        field_result.flags |= UASSET_PROPERTY_DELTA_DUPLICATE_TAGS;
                        ++result->summary.duplicate_tag_count;
                    }
                    continue;
                }
                field_result.tag_ordinal = static_cast<std::uint32_t>(tag_index);
                field_result.matched_tag_count = 1U;
                const TaggedPropertyTag& tag = tags[tag_index];
                const uasset_property_delta_field& field = context->fields[field_index];
                field_result.has_tag_identity = 1U;
                field_result.tag_name = public_name(tag.name);
                field_result.tag_root_type = public_name(tag_root_type(tag));
                field_result.tag_array_index = tag.has_array_index ? tag.array_index : 0;
                field_result.tag_has_array_index = tag.has_array_index ? 1U : 0U;
                if ((field.flags & UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX) == 0U) {
                    field_result.array_index = tag.has_array_index ? tag.array_index : 0;
                }
                field_result.tag_has_property_guid = tag.has_property_guid ? 1U : 0U;
                if (tag.has_property_guid) {
                    copy_guid(tag.property_guid, field_result.tag_property_guid);
                }
                if (tag.has_property_guid &&
                    (field.flags & UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID) != 0U) {
                    std::uint8_t bytes[16] = {};
                    copy_guid(tag.property_guid, bytes);
                    bool has_effective_name = false;
                    bool name_matches = false;
                    if ((field.flags & UASSET_PROPERTY_DELTA_HAS_NAME) != 0U) {
                        const NameRef effective_name = from_public(field.name);
                        has_effective_name = true;
                        name_matches = tag.name.index == effective_name.index &&
                                       tag.name.number == effective_name.number;
                    } else if ((field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U) {
                        const SchemaNodeRecord& node = schema_view.nodes[field.schema_node_index];
                        const NameRef effective_name = from_public(node.info.name);
                        const Package& node_package =
                            libuasset::schema_detail::schema_package_for_node(
                                options.schema_node_packages, field.schema_node_index, source);
                        has_effective_name = true;
                        name_matches = libuasset::schema_detail::name_refs_match(
                            node_package, effective_name, source, tag.name);
                    }
                    if (std::memcmp(bytes, field.property_guid, sizeof(bytes)) == 0 &&
                        has_effective_name && !name_matches) {
                        field_result.flags |= UASSET_PROPERTY_DELTA_GUID_REDIRECTED;
                        ++result->summary.guid_redirected_count;
                    }
                }
                if (tag.skipped_serialize) {
                    field_result.flags |= UASSET_PROPERTY_DELTA_SKIPPED_SERIALIZE;
                    ++result->summary.skipped_tag_count;
                    if ((field.flags & UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE) == 0U) {
                        if (options.allow_skipped_without_default) {
                            continue;
                        }
                        return tagged_error(
                            error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                            "SkippedSerialize tag requires a caller-provided default value",
                            GSection);
                    }
                    std::span<const std::uint8_t> default_bytes; if (field.default_value_size != 0U) { default_bytes = std::span<const std::uint8_t>(field.default_value, field.default_value_size); }
                    ValueResult<DecodedPropertyValue> default_value = decode_default_value(
                        source, default_bytes, schema == nullptr ? nullptr : &schema_view, options.schema_node_packages,
                        field_result.schema_node_index,
                        (field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U,
                        from_public(field_result.name), from_public(field_result.root_type),
                        );
                    if (!default_value) {
                        return set_error(error, default_value.error());
                    }
                    result->values[field_index] = new uasset_property_value{std::move(*default_value)};
                    field_result.flags |= UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED;
                    field_result.has_value = 1U;
                    ++result->summary.reconstructed_default_count;
                    continue;
                }
                if (tag_values[tag_index] == nullptr && tag.has_value_bytes) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Matched tag value region is out of bounds", GSection);
                }
                std::span<const std::uint8_t> value_bytes;
                if (tag_values[tag_index] != nullptr && tag_value_sizes[tag_index] != 0U) {
                    value_bytes = std::span<const std::uint8_t>(tag_values[tag_index],
                                                                tag_value_sizes[tag_index]);
                }
                ValueResult<DecodedPropertyValue> decoded = libuasset::decode_tagged_property_value(
                    source, tag, value_bytes, source.limits);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                result->values[field_index] = new uasset_property_value{std::move(*decoded)};
                field_result.has_value = 1U;
                field_result.flags |= UASSET_PROPERTY_DELTA_PRESENT;
                ++result->summary.present_count;
                if (options.matched_tag_bytes != nullptr) {
                    std::vector<std::uint8_t> bytes;
                    if (tag.root_type_name == "BoolProperty") {
                        bytes.push_back(tag.bool_true ? 1U : 0U);
                    } else if (tag_values[tag_index] != nullptr &&
                               tag_value_sizes[tag_index] != 0U) {
                        bytes.assign(tag_values[tag_index],
                                     tag_values[tag_index] + tag_value_sizes[tag_index]);
                    }
                    (*options.matched_tag_bytes)[field_index] = std::move(bytes);
                }
            }
            for (std::uint32_t field_index = 0U; field_index < context->field_count;
                 ++field_index) {
                uasset_property_delta_field_result& field_result = result->fields[field_index];
                if ((field_result.flags &
                     (UASSET_PROPERTY_DELTA_PRESENT | UASSET_PROPERTY_DELTA_AMBIGUOUS)) != 0U ||
                    field_result.tag_ordinal != GNoTag) {
                    continue;
                }
                const uasset_property_delta_field& field = context->fields[field_index];
                if ((field.flags & UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE) != 0U) {
                    std::span<const std::uint8_t> default_bytes; if (field.default_value_size != 0U) { default_bytes = std::span<const std::uint8_t>(field.default_value, field.default_value_size); }
                    ValueResult<DecodedPropertyValue> default_value = decode_default_value(
                        source, default_bytes, schema == nullptr ? nullptr : &schema_view, options.schema_node_packages,
                        field_result.schema_node_index,
                        (field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U,
                        from_public(field_result.name), from_public(field_result.root_type),
                        );
                    if (!default_value) {
                        return set_error(error, default_value.error());
                    }
                    result->values[field_index] = new uasset_property_value{std::move(*default_value)};
                    field_result.flags |= UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED;
                    field_result.has_value = 1U;
                    ++result->summary.reconstructed_default_count;
                } else if ((field_result.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U) {
                    continue;
                } else {
                    field_result.flags |= UASSET_PROPERTY_DELTA_UNRESOLVED;
                    ++result->summary.unresolved_count;
                }
            }
            *out_result = result.release();
            return UASSET_OK;
        },
        GSection, "Unexpected property delta resolution failure");
}

} // namespace libuasset::property_delta_detail

uasset_status uasset_package_resolve_property_delta(const uasset_package* package, uint32_t export_index,
                                            const uasset_schema_list* schema,
                                            const uasset_property_delta_context* context,
                                            uasset_property_delta_result** out_result,
                                            uasset_error* error) {
    if (package == nullptr) {
        if (error != nullptr) {
            uasset_error_clear(error);
        }
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Package is required", GSection);
    }
    const libuasset::property_delta_detail::PropertyDeltaInternalOptions options;
    return libuasset::property_delta_detail::resolve_property_delta_internal(
        package->package, export_index, schema, context, options, out_result, error);
}

uasset_status uasset_property_delta_result_get_summary(const uasset_property_delta_result* result,
                                               uasset_property_delta_summary* out_summary,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out_summary == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Result and output are required", GSection);
            }
            *out_summary = result->summary;
            out_summary->struct_size = sizeof(*out_summary);
            return UASSET_OK;
        },
        GSection, "Unexpected property delta summary read failure");
}

uasset_status uasset_property_delta_result_get_filter_summary(const uasset_property_delta_result* result,
                                                      uasset_property_delta_filter_summary* out_summary,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out_summary == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Result and output are required", GSection);
            }
            *out_summary = result->filter_summary;
            out_summary->struct_size = sizeof(*out_summary);
            return UASSET_OK;
        },
        GSection, "Unexpected property delta filter summary read failure");
}

uint32_t uasset_property_delta_result_field_count(const uasset_property_delta_result* result) {
    return result == nullptr ? 0U : static_cast<uint32_t>(result->fields.size());
}

uasset_status uasset_property_delta_result_get_field(const uasset_property_delta_result* result,
                                             uint32_t field_index,
                                             uasset_property_delta_field_result* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out == nullptr || field_index >= result->fields.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid delta field index or output", GSection);
            }
            *out = result->fields[field_index];
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected property delta field read failure");
}

uasset_status uasset_property_delta_result_get_value(const uasset_property_delta_result* result,
                                             uint32_t field_index,
                                             const uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out_value == nullptr || field_index >= result->values.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid delta value index or output", GSection);
            }
            *out_value = result->values[field_index];
            return UASSET_OK;
        },
        GSection, "Unexpected property delta value read failure");
}

void uasset_property_delta_result_release(uasset_property_delta_result* result) {
    delete result;
}
