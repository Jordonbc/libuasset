// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_delta.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_property_delta_internal.h"
#include "api/advanced/property/c_api_values_internal.h"
#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/property_delta_internal.h"
#include "schema/schema_node_view.h"

struct uasset_property_delta_result {
    libuasset::property_delta_detail::PropertyDeltaResult result;
    std::vector<uasset_property_value*> values;

    ~uasset_property_delta_result();
};

uasset_property_delta_result::~uasset_property_delta_result() {
    for (uasset_property_value* value : values) {
        delete value;
    }
}

namespace {

constexpr const char* GSection = "property-delta";
constexpr std::uint32_t GNoTag = UINT32_MAX;
constexpr std::uint32_t GNoSchemaNode = UASSET_SCHEMA_NO_INDEX;

using libuasset::DecodedPropertyValue;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::Package;
using libuasset::SchemaNodeRecord;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::property_delta_detail::PropertyDeltaContext;
using libuasset::property_delta_detail::PropertyDeltaField;
using libuasset::property_delta_detail::PropertyDeltaFieldResult;
using libuasset::property_delta_detail::PropertyDeltaFilterSummary;
using libuasset::property_delta_detail::PropertyDeltaFlagPolicy;
using libuasset::property_delta_detail::PropertyDeltaInternalOptions;
using libuasset::property_delta_detail::PropertyDeltaResult;
using libuasset::property_delta_detail::PropertyDeltaSummary;
using libuasset::schema_detail::SchemaNodeView;

static_assert(libuasset::property_delta_detail::GDeltaFieldHasName ==
              UASSET_PROPERTY_DELTA_HAS_NAME);
static_assert(libuasset::property_delta_detail::GDeltaFieldHasRootType ==
              UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE);
static_assert(libuasset::property_delta_detail::GDeltaFieldHasPropertyGuid ==
              UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID);
static_assert(libuasset::property_delta_detail::GDeltaFieldHasArrayIndex ==
              UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX);
static_assert(libuasset::property_delta_detail::GDeltaFieldHasDefaultValue ==
              UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE);
static_assert(libuasset::property_delta_detail::GDeltaFieldHasSchemaNode ==
              UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE);
static_assert(libuasset::property_delta_detail::GDeltaSaveContextFilter ==
              UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER);
static_assert(libuasset::property_delta_detail::GDeltaSaveContextDuplicateArchive ==
              UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE);
static_assert(libuasset::property_delta_detail::GDeltaSaveContextDuplicateForPie ==
              UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE);
static_assert(libuasset::property_delta_detail::GDeltaSaveContextEditorOnlyFiltering ==
              UASSET_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING);
static_assert(libuasset::property_delta_detail::GDeltaSaveContextSerializingDefaults ==
              UASSET_PROPERTY_DELTA_SAVE_CONTEXT_SERIALIZING_DEFAULTS);
static_assert(libuasset::property_delta_detail::GDeltaSavePropertyTransient ==
              UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT);
static_assert(libuasset::property_delta_detail::GDeltaSavePropertyDuplicateTransient ==
              UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT);
static_assert(libuasset::property_delta_detail::GDeltaSavePropertyNonPieDuplicateTransient ==
              UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT);
static_assert(libuasset::property_delta_detail::GDeltaSavePropertyDeprecated ==
              UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED);
static_assert(libuasset::property_delta_detail::GDeltaSavePropertyNonTransactional ==
              UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL);
static_assert(libuasset::property_delta_detail::GDeltaSavePropertyDevelopmentAsset ==
              UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET);
static_assert(libuasset::property_delta_detail::GDeltaSavePropertySkipSerialization ==
              UASSET_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION);
static_assert(libuasset::property_delta_detail::GDeltaSavePropertyEditorOnly ==
              UASSET_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY);
static_assert(libuasset::property_delta_detail::GDeltaResultPresent ==
              UASSET_PROPERTY_DELTA_PRESENT);
static_assert(libuasset::property_delta_detail::GDeltaResultDefaultReconstructed ==
              UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED);
static_assert(libuasset::property_delta_detail::GDeltaResultGuidRedirected ==
              UASSET_PROPERTY_DELTA_GUID_REDIRECTED);
static_assert(libuasset::property_delta_detail::GDeltaResultDuplicateTags ==
              UASSET_PROPERTY_DELTA_DUPLICATE_TAGS);
static_assert(libuasset::property_delta_detail::GDeltaResultAmbiguous ==
              UASSET_PROPERTY_DELTA_AMBIGUOUS);
static_assert(libuasset::property_delta_detail::GDeltaResultSkippedSerialize ==
              UASSET_PROPERTY_DELTA_SKIPPED_SERIALIZE);
static_assert(libuasset::property_delta_detail::GDeltaResultUnresolved ==
              UASSET_PROPERTY_DELTA_UNRESOLVED);
static_assert(libuasset::property_delta_detail::GDeltaResultFiltered ==
              UASSET_PROPERTY_DELTA_FILTERED);
static_assert(libuasset::property_delta_detail::GDeltaResultFilteredTagPresent ==
              UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT);
static_assert(libuasset::property_delta_detail::GDeltaResultClassifiedTransient ==
              UASSET_PROPERTY_DELTA_CLASSIFIED_TRANSIENT);
static_assert(libuasset::property_delta_detail::GDeltaResultClassifiedDuplicateTransient ==
              UASSET_PROPERTY_DELTA_CLASSIFIED_DUPLICATE_TRANSIENT);
static_assert(libuasset::property_delta_detail::GDeltaResultClassifiedNonPieDuplicateTransient ==
              UASSET_PROPERTY_DELTA_CLASSIFIED_NON_PIE_DUPLICATE_TRANSIENT);
static_assert(libuasset::property_delta_detail::GDeltaResultClassifiedDeprecated ==
              UASSET_PROPERTY_DELTA_CLASSIFIED_DEPRECATED);
static_assert(libuasset::property_delta_detail::GDeltaResultClassifiedNonTransactional ==
              UASSET_PROPERTY_DELTA_CLASSIFIED_NON_TRANSACTIONAL);
static_assert(libuasset::property_delta_detail::GDeltaResultClassifiedDevelopmentAsset ==
              UASSET_PROPERTY_DELTA_CLASSIFIED_DEVELOPMENT_ASSET);
static_assert(libuasset::property_delta_detail::GDeltaResultClassifiedSkipSerialization ==
              UASSET_PROPERTY_DELTA_CLASSIFIED_SKIP_SERIALIZATION);
static_assert(libuasset::property_delta_detail::GDeltaResultClassifiedEditorOnly ==
              UASSET_PROPERTY_DELTA_CLASSIFIED_EDITOR_ONLY);

/** Validates public context and translates fields into C-neutral form. */
Status translate_delta_context(const Package& source, std::uint32_t export_index,
                               const uasset_property_delta_context* context,
                               const SchemaNodeView& schema,
                               std::vector<PropertyDeltaField>& field_storage,
                               PropertyDeltaFlagPolicy& policy_storage, PropertyDeltaContext& out) {
    if (context == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Context and output are required", GSection));
    }
    if (context->struct_size != sizeof(*context)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid delta context structure", GSection));
    }
    if (context->field_count != 0U && context->fields == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid delta context structure", GSection));
    }
    if (context->reserved0 != 0U ||
        (context->save_context_flags &
         ~libuasset::property_delta_detail::GDeltaSaveContextAllFlags) != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid delta save-context flags", GSection));
    }
    const std::uint32_t save_context_flags = context->save_context_flags;
    if ((save_context_flags & UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE) != 0U &&
        (save_context_flags & UASSET_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE) == 0U) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "PIE duplication requires the duplication archive context", GSection));
    }
    const uasset_property_delta_flag_policy* flag_policy = context->flag_policy;
    if (flag_policy != nullptr &&
        (flag_policy->struct_size != sizeof(*flag_policy) || flag_policy->reserved0 != 0U)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid delta flag policy structure", GSection));
    }
    if (export_index >= source.exports.entries().size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    field_storage.resize(context->field_count);
    for (std::uint32_t index = 0U; index < context->field_count; ++index) {
        const uasset_property_delta_field& field = context->fields[index];
        if (field.struct_size != sizeof(field) ||
            (field.flags & ~libuasset::property_delta_detail::GDeltaFieldAllFlags) != 0U ||
            (field.flags & (UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE |
                            UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID)) == 0U ||
            ((field.flags & UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE) != 0U &&
             field.default_value == nullptr && field.default_value_size != 0U)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Invalid delta field record", GSection));
        }
        if (field.reserved0 != 0U ||
            (field.save_property_flags &
             ~libuasset::property_delta_detail::GDeltaSavePropertyAllFlags) != 0U) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Invalid delta field save classification", GSection));
        }
        if ((field.flags & UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE) != 0U &&
            (schema.nodes.empty() || field.schema_node_index >= schema.nodes.size() ||
             schema.nodes[field.schema_node_index].info.kind != libuasset::GSchemaKindField)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Delta field schema node is invalid", GSection));
        }
        PropertyDeltaField& translated = field_storage[index];
        translated.flags = field.flags;
        translated.name = {field.name.index, field.name.number};
        translated.root_type = {field.root_type.index, field.root_type.number};
        translated.array_index = field.array_index;
        translated.schema_node_index = field.schema_node_index;
        std::memcpy(translated.property_guid.data(), field.property_guid,
                    translated.property_guid.size());
        if (field.default_value_size != 0U) {
            translated.default_value =
                std::span<const std::uint8_t>(field.default_value, field.default_value_size);
        }
        translated.save_property_flags = field.save_property_flags;
    }
    if (flag_policy != nullptr) {
        policy_storage.transient_mask = flag_policy->transient_mask;
        policy_storage.duplicate_transient_mask = flag_policy->duplicate_transient_mask;
        policy_storage.non_pie_duplicate_transient_mask =
            flag_policy->non_pie_duplicate_transient_mask;
        policy_storage.deprecated_mask = flag_policy->deprecated_mask;
        policy_storage.non_transactional_mask = flag_policy->non_transactional_mask;
        policy_storage.development_asset_mask = flag_policy->development_asset_mask;
        policy_storage.skip_serialization_mask = flag_policy->skip_serialization_mask;
        policy_storage.editor_only_mask = flag_policy->editor_only_mask;
    }
    out.fields = field_storage;
    out.save_context_flags = save_context_flags;
    out.flag_policy = flag_policy != nullptr ? &policy_storage : nullptr;
    return {};
}

/** Publishes a private result as the opaque public handle. */
uasset_status publish_property_delta_result(PropertyDeltaResult&& resolved,
                                            uasset_property_delta_result** out_result) {
    std::unique_ptr<uasset_property_delta_result> handle =
        std::make_unique<uasset_property_delta_result>();
    handle->result = std::move(resolved);
    handle->values.assign(handle->result.values.size(), nullptr);
    for (std::size_t index = 0U; index < handle->result.values.size(); ++index) {
        if (handle->result.values[index].has_value()) {
            handle->values[index] =
                new uasset_property_value{std::move(*handle->result.values[index])};
            handle->result.values[index].reset();
        }
    }
    *out_result = handle.release();
    return UASSET_OK;
}

} // namespace

namespace libuasset::c_api_detail {

uasset_status resolve_property_delta_boundary(const Package& source, std::uint32_t export_index,
                                              const SchemaNodeView& schema,
                                              const uasset_property_delta_context* context,
                                              const PropertyDeltaInternalOptions& options,
                                              uasset_property_delta_result** out_result,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (context == nullptr || out_result == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Context and output are required", GSection);
            }
            std::vector<PropertyDeltaField> field_storage;
            PropertyDeltaFlagPolicy policy_storage;
            PropertyDeltaContext internal_context;
            const Status translated =
                translate_delta_context(source, export_index, context, schema, field_storage,
                                        policy_storage, internal_context);
            if (!translated) {
                return set_error(error, translated.error());
            }
            ValueResult<PropertyDeltaResult> resolved =
                property_delta_detail::resolve_property_delta(source, export_index, schema,
                                                              internal_context, options);
            if (!resolved) {
                return set_error(error, resolved.error());
            }
            return publish_property_delta_result(std::move(*resolved), out_result);
        },
        GSection, "Unexpected property delta resolution failure");
}

} // namespace libuasset::c_api_detail

uasset_status uasset_package_resolve_property_delta(const uasset_package* package,
                                                    uint32_t export_index,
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
    const SchemaNodeView schema_view{schema == nullptr
                                         ? std::span<const SchemaNodeRecord>{}
                                         : std::span<const SchemaNodeRecord>(schema->nodes)};
    const PropertyDeltaInternalOptions options;
    return libuasset::c_api_detail::resolve_property_delta_boundary(
        package->package, export_index, schema_view, context, options, out_result, error);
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
            const PropertyDeltaSummary& source = result->result.summary;
            uasset_property_delta_summary summary{};
            summary.struct_size = sizeof(summary);
            summary.field_count = source.field_count;
            summary.present_count = source.present_count;
            summary.reconstructed_default_count = source.reconstructed_default_count;
            summary.guid_redirected_count = source.guid_redirected_count;
            summary.duplicate_tag_count = source.duplicate_tag_count;
            summary.ambiguous_count = source.ambiguous_count;
            summary.skipped_tag_count = source.skipped_tag_count;
            summary.unresolved_count = source.unresolved_count;
            summary.unmatched_tag_count = source.unmatched_tag_count;
            summary.export_index = source.export_index;
            summary.has_script_block = source.has_script_block ? 1U : 0U;
            *out_summary = summary;
            return UASSET_OK;
        },
        GSection, "Unexpected property delta summary read failure");
}

uasset_status
uasset_property_delta_result_get_filter_summary(const uasset_property_delta_result* result,
                                                uasset_property_delta_filter_summary* out_summary,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out_summary == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Result and output are required", GSection);
            }
            const PropertyDeltaFilterSummary& source = result->result.filter_summary;
            uasset_property_delta_filter_summary summary{};
            summary.struct_size = sizeof(summary);
            summary.save_context_flags = source.save_context_flags;
            summary.classified_count = source.classified_count;
            summary.filtered_count = source.filtered_count;
            summary.filtered_tag_present_count = source.filtered_tag_present_count;
            summary.transient_count = source.transient_count;
            summary.duplicate_transient_count = source.duplicate_transient_count;
            summary.non_pie_duplicate_transient_count = source.non_pie_duplicate_transient_count;
            summary.deprecated_count = source.deprecated_count;
            summary.non_transactional_count = source.non_transactional_count;
            summary.development_asset_count = source.development_asset_count;
            summary.skip_serialization_count = source.skip_serialization_count;
            summary.editor_only_count = source.editor_only_count;
            *out_summary = summary;
            return UASSET_OK;
        },
        GSection, "Unexpected property delta filter summary read failure");
}

uint32_t uasset_property_delta_result_field_count(const uasset_property_delta_result* result) {
    return result == nullptr ? 0U : static_cast<uint32_t>(result->result.fields.size());
}

uasset_status uasset_property_delta_result_get_field(const uasset_property_delta_result* result,
                                                     uint32_t field_index,
                                                     uasset_property_delta_field_result* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out == nullptr ||
                field_index >= result->result.fields.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid delta field index or output", GSection);
            }
            const PropertyDeltaFieldResult& source =
                result->result.fields[static_cast<std::size_t>(field_index)];
            uasset_property_delta_field_result field{};
            field.struct_size = sizeof(field);
            field.flags = source.flags;
            field.field_index = source.field_index;
            field.tag_ordinal = source.tag_ordinal;
            field.schema_node_index = source.schema_node_index;
            field.array_index = source.array_index;
            field.matched_tag_count = source.matched_tag_count;
            field.name = {source.name.index, source.name.number};
            field.root_type = {source.root_type.index, source.root_type.number};
            std::memcpy(field.property_guid, source.property_guid.data(),
                        sizeof(field.property_guid));
            field.has_property_guid = source.has_property_guid ? 1U : 0U;
            field.has_value = source.has_value ? 1U : 0U;
            field.has_schema_identity = source.has_schema_identity ? 1U : 0U;
            field.tag_name = {source.tag_name.index, source.tag_name.number};
            field.tag_root_type = {source.tag_root_type.index, source.tag_root_type.number};
            field.tag_array_index = source.tag_array_index;
            std::memcpy(field.tag_property_guid, source.tag_property_guid.data(),
                        sizeof(field.tag_property_guid));
            field.has_tag_identity = source.has_tag_identity ? 1U : 0U;
            field.tag_has_array_index = source.tag_has_array_index ? 1U : 0U;
            field.tag_has_property_guid = source.tag_has_property_guid ? 1U : 0U;
            *out = field;
            return UASSET_OK;
        },
        GSection, "Unexpected property delta field read failure");
}

uasset_status uasset_property_delta_result_get_value(const uasset_property_delta_result* result,
                                                     uint32_t field_index,
                                                     const uasset_property_value** out_value,
                                                     uasset_error* error) {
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
