// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/class_resolution.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

#include "api/advanced/property/c_api_property_delta_internal.h"
#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "property/property_delta_internal.h"
#include "schema/class_resolution_internal.h"
#include "schema/external_schema_context.h"
#include "schema/schema_node_view.h"

namespace {

constexpr const char* GSection = "class-property-resolution";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::size_t GMaxSchemaCompareDepth = 256U;
constexpr std::uint32_t GResolutionAllFlags = UASSET_CLASS_PROPERTY_USE_CLASS_REFERENCE |
                                              UASSET_CLASS_PROPERTY_CDO_EXPORT |
                                              UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE;
constexpr std::uint32_t GOverrideAllFlags = UASSET_CLASS_PROPERTY_FIELD_HAS_DEFAULT_VALUE |
                                            UASSET_CLASS_PROPERTY_FIELD_HAS_ARRAY_INDEX |
                                            UASSET_CLASS_PROPERTY_FIELD_HAS_PROPERTY_GUID;
constexpr std::uint32_t GSavePropertyAllFlags =
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION |
    UASSET_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY;

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::resolve_property_delta_boundary;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::class_resolution_detail::ClassResolutionResult;
using libuasset::class_resolution_detail::resolve_class_schema;
using libuasset::property_delta_detail::PropertyDeltaInternalOptions;
using libuasset::schema_detail::SchemaNodeView;

/** Builds a structured error for this API with no output committed. */
uasset_status request_error(uasset_error* error, libuasset::ErrorCategory category,
                            std::string message, std::string path = {}) {
    libuasset::Error source;
    source.category = category;
    source.message = std::move(message);
    source.section = GSection;
    source.path = std::move(path);
    source.no_output = true;
    return set_error(error, source);
}

/** Collects top-level field node indices from the resolved schema tree. */
bool collect_fields(const libuasset::ParsedSchemaList& schema, std::vector<std::uint32_t>& out,
                    libuasset::Error& error) {
    out.clear();
    if (schema.nodes.empty()) {
        error = libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                      "Schema list has no synthetic root node", GSection);
        return false;
    }
    std::uint32_t child = schema.nodes[0].info.first_child;
    std::size_t visited = 0U;
    while (child != UASSET_SCHEMA_NO_INDEX) {
        if (child >= schema.nodes.size() || visited >= schema.nodes.size()) {
            error = libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                          "Schema list tree links are malformed", GSection);
            return false;
        }
        ++visited;
        if (schema.nodes[child].info.kind == libuasset::GSchemaKindField) {
            out.push_back(child);
        }
        child = schema.nodes[child].info.next_sibling;
    }
    return true;
}

/** Compares stored file and custom version contexts for default derivation. */
enum class VersionContextDifference {
    /** Stored version contexts are identical. */
    none,
    /** Legacy/UE4/UE5/licensee file versions differ. */
    file_versions,
    /** Custom version entries differ by key or stored value. */
    custom_versions
};

/** Returns which stored version context component differs between two packages. */
VersionContextDifference version_context_difference(const libuasset::Package& left,
                                                    const libuasset::Package& right) {
    const libuasset::PackageFileVersion& left_file = left.summary.versions;
    const libuasset::PackageFileVersion& right_file = right.summary.versions;
    if (left_file.legacy_file_version != right_file.legacy_file_version ||
        left_file.legacy_ue3_version != right_file.legacy_ue3_version ||
        left_file.ue4 != right_file.ue4 || left_file.ue5 != right_file.ue5 ||
        left_file.licensee != right_file.licensee ||
        left_file.legacy_ue3_field_present != right_file.legacy_ue3_field_present ||
        left_file.ue5_field_present != right_file.ue5_field_present) {
        return VersionContextDifference::file_versions;
    }
    const std::vector<libuasset::CustomVersionEntry> left_custom =
        left.summary.custom_versions.sorted_entries();
    const std::vector<libuasset::CustomVersionEntry> right_custom =
        right.summary.custom_versions.sorted_entries();
    if (left_custom.size() != right_custom.size()) {
        return VersionContextDifference::custom_versions;
    }
    for (std::size_t index = 0U; index < left_custom.size(); ++index) {
        if (!(left_custom[index].key == right_custom[index].key) ||
            left_custom[index].version != right_custom[index].version) {
            return VersionContextDifference::custom_versions;
        }
    }
    return VersionContextDifference::none;
}

/** Resolves one FName index/number pair to full text including a numeric suffix. */
std::string resolved_name_text(const libuasset::Package& package, std::int32_t index,
                               std::int32_t number) {
    const libuasset::NameEntry* entry = package.names.get(index);
    if (entry == nullptr) {
        return {};
    }
    std::string text = entry->name.to_utf8();
    if (number != 0) {
        text.push_back('_');
        text += std::to_string(number);
    }
    return text;
}

/** Recursively compares two schema nodes by resolved names and layout metadata. */
bool schema_nodes_compatible(
    const libuasset::ParsedSchemaList& left,
    const std::vector<libuasset::struct_schema_detail::SchemaPackageRef>& left_sources,
    std::uint32_t left_index, const libuasset::ParsedSchemaList& right,
    const std::vector<libuasset::struct_schema_detail::SchemaPackageRef>& right_sources,
    std::uint32_t right_index, std::size_t depth) {
    if (depth > GMaxSchemaCompareDepth || left_index >= left.nodes.size() ||
        right_index >= right.nodes.size() || left_index >= left_sources.size() ||
        right_index >= right_sources.size()) {
        return false;
    }
    const libuasset::Package* left_package = left_sources[left_index].package;
    const libuasset::Package* right_package = right_sources[right_index].package;
    if (left_package == nullptr || right_package == nullptr) {
        return false;
    }
    const libuasset::SchemaNodeDescriptor& left_info = left.nodes[left_index].info;
    const libuasset::SchemaNodeDescriptor& right_info = right.nodes[right_index].info;
    const std::string left_name =
        resolved_name_text(*left_package, left_info.name.index, left_info.name.number);
    const std::string right_name =
        resolved_name_text(*right_package, right_info.name.index, right_info.name.number);
    const std::string left_type =
        resolved_name_text(*left_package, left_info.type_name.index, left_info.type_name.number);
    const std::string right_type =
        resolved_name_text(*right_package, right_info.type_name.index, right_info.type_name.number);
    if (left_info.kind != right_info.kind || left_info.role != right_info.role ||
        left_info.property_kind != right_info.property_kind ||
        left_info.array_dim != right_info.array_dim ||
        left_info.element_size != right_info.element_size ||
        left_info.property_flags != right_info.property_flags ||
        left_info.has_bool_layout != right_info.has_bool_layout ||
        left_info.bool_field_size != right_info.bool_field_size ||
        left_info.bool_byte_offset != right_info.bool_byte_offset ||
        left_info.bool_byte_mask != right_info.bool_byte_mask ||
        left_info.bool_field_mask != right_info.bool_field_mask ||
        left_info.bool_bool_size != right_info.bool_bool_size ||
        left_info.bool_native_bool != right_info.bool_native_bool ||
        !libuasset::object_paths_equal(left_name, right_name) ||
        !libuasset::object_paths_equal(left_type, right_type)) {
        return false;
    }
    std::uint32_t left_child = left_info.first_child;
    std::uint32_t right_child = right_info.first_child;
    std::size_t visited = 0U;
    while (left_child != UASSET_SCHEMA_NO_INDEX || right_child != UASSET_SCHEMA_NO_INDEX) {
        if (left_child == UASSET_SCHEMA_NO_INDEX || right_child == UASSET_SCHEMA_NO_INDEX ||
            visited > left.nodes.size() + right.nodes.size()) {
            return false;
        }
        if (!schema_nodes_compatible(left, left_sources, left_child, right, right_sources,
                                     right_child, depth + 1U)) {
            return false;
        }
        ++visited;
        left_child = left.nodes[left_child].info.next_sibling;
        right_child = right.nodes[right_child].info.next_sibling;
    }
    return true;
}

/** Returns true when source and target classes have matching identity and schema. */
bool class_schemas_compatible(const ClassResolutionResult& target,
                              const ClassResolutionResult& source) {
    if (target.source_package == nullptr || source.source_package == nullptr ||
        target.export_index >= target.source_package->exports.entries().size() ||
        source.export_index >= source.source_package->exports.entries().size()) {
        return false;
    }
    const libuasset::ExportEntry& target_entry =
        target.source_package->exports.entries()[target.export_index];
    const libuasset::ExportEntry& source_entry =
        source.source_package->exports.entries()[source.export_index];
    if (!libuasset::object_paths_equal(
            resolved_name_text(*target.source_package, target_entry.object_name.index,
                               target_entry.object_name.number),
            resolved_name_text(*source.source_package, source_entry.object_name.index,
                               source_entry.object_name.number))) {
        return false;
    }
    std::vector<std::uint32_t> target_fields;
    std::vector<std::uint32_t> source_fields;
    libuasset::Error error;
    if (!collect_fields(target.schema, target_fields, error) ||
        !collect_fields(source.schema, source_fields, error) ||
        target_fields.size() != source_fields.size()) {
        return false;
    }
    for (std::size_t index = 0U; index < target_fields.size(); ++index) {
        if (!schema_nodes_compatible(target.schema, target.node_sources, target_fields[index],
                                     source.schema, source.node_sources, source_fields[index],
                                     0U)) {
            return false;
        }
    }
    return true;
}

/** Builds property delta fields for the automatic class schema. */
void build_fields(const std::vector<std::uint32_t>& field_nodes,
                  const std::vector<const uasset_class_property_field_override*>& overrides,
                  const std::vector<std::vector<std::uint8_t>>& derived_defaults,
                  const std::vector<std::uint8_t>& derived_present, bool include_caller_defaults,
                  bool include_derived_defaults, std::vector<uasset_property_delta_field>& out) {
    const std::size_t count = field_nodes.size();
    out.assign(count, uasset_property_delta_field{});
    for (std::size_t index = 0U; index < count; ++index) {
        uasset_property_delta_field& field = out[index];
        field.struct_size = sizeof(field);
        field.flags = UASSET_PROPERTY_DELTA_HAS_SCHEMA_NODE;
        field.schema_node_index = field_nodes[index];
        const uasset_class_property_field_override* override = overrides[index];
        if (override != nullptr) {
            field.save_property_flags = override->save_property_flags;
            if ((override->flags & UASSET_CLASS_PROPERTY_FIELD_HAS_ARRAY_INDEX) != 0U) {
                field.flags |= UASSET_PROPERTY_DELTA_HAS_ARRAY_INDEX;
                field.array_index = override->array_index;
            }
            if ((override->flags & UASSET_CLASS_PROPERTY_FIELD_HAS_PROPERTY_GUID) != 0U) {
                field.flags |= UASSET_PROPERTY_DELTA_HAS_PROPERTY_GUID;
                std::memcpy(field.property_guid, override->property_guid,
                            sizeof(field.property_guid));
            }
            if (include_caller_defaults &&
                (override->flags & UASSET_CLASS_PROPERTY_FIELD_HAS_DEFAULT_VALUE) != 0U) {
                field.flags |= UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
                field.default_value = override->default_value;
                field.default_value_size = override->default_value_size;
            }
        }
        if ((field.flags & UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE) == 0U &&
            include_derived_defaults && derived_present[index] != 0U) {
            field.flags |= UASSET_PROPERTY_DELTA_HAS_DEFAULT_VALUE;
            field.default_value = derived_defaults[index].data();
            field.default_value_size = derived_defaults[index].size();
        }
    }
}

} // namespace

uasset_status uasset_package_resolve_class_properties(
    const uasset_package* package, const uasset_class_property_resolution_request* request,
    uasset_property_delta_result** out_result, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || request == nullptr || out_result == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, request and output are required", GSection);
            }
            if (request->struct_size != sizeof(*request) ||
                (request->flags & ~GResolutionAllFlags) != 0U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid class property resolution request", GSection);
            }
            if (request->field_override_count != 0U && request->field_overrides == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Field override records are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (request->export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            if ((request->flags & UASSET_CLASS_PROPERTY_CDO_EXPORT) != 0U &&
                (source.exports.entries()[request->export_index].object_flags &
                 GClassDefaultObjectFlag) == 0U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export is not flagged as a class default object", GSection);
            }
            const uasset_class_property_default_source* default_source = request->default_source;
            if ((request->flags & UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE) != 0U) {
                if (default_source == nullptr ||
                    default_source->struct_size != sizeof(*default_source) ||
                    default_source->reserved0 != 0U || default_source->reserved1 != 0U) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Invalid default source record", GSection);
                }
                const libuasset::Package& default_package =
                    default_source->package != nullptr ? default_source->package->package : source;
                if (default_source->export_index >= default_package.exports.entries().size()) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Default source export index is out of range", GSection);
                }
                if (default_package.byte_swapped != source.byte_swapped) {
                    return tagged_error(
                        error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Default source and target packages have different byte orders; "
                        "cross-endian default derivation is unsupported",
                        GSection);
                }
                const VersionContextDifference version_difference =
                    version_context_difference(default_package, source);
                if (version_difference != VersionContextDifference::none) {
                    return tagged_error(
                        error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        version_difference == VersionContextDifference::file_versions
                            ? "Default source and target packages have different stored file "
                              "versions; cross-version default derivation is unsupported"
                            : "Default source and target packages have different stored custom "
                              "versions; cross-version default derivation is unsupported",
                        GSection);
                }
            }
            for (std::uint32_t index = 0U; index < request->field_override_count; ++index) {
                const uasset_class_property_field_override& override =
                    request->field_overrides[index];
                if (override.struct_size != sizeof(override) ||
                    (override.flags & ~GOverrideAllFlags) != 0U || override.reserved0 != 0U ||
                    (override.save_property_flags & ~GSavePropertyAllFlags) != 0U ||
                    ((override.flags & UASSET_CLASS_PROPERTY_FIELD_HAS_DEFAULT_VALUE) != 0U &&
                     override.default_value == nullptr && override.default_value_size != 0U)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Invalid field override record", GSection);
                }
            }

            std::int32_t class_reference = request->class_reference;
            if ((request->flags & UASSET_CLASS_PROPERTY_USE_CLASS_REFERENCE) == 0U) {
                class_reference = source.exports.entries()[request->export_index].class_index;
            }
            std::optional<libuasset::external_schema_detail::ContextSchemaEnvironment>
                context_environment;
            if (request->context != nullptr) {
                context_environment.emplace(*request->context);
            }
            const libuasset::SchemaResolutionEnvironment* environment =
                context_environment.has_value() ? &*context_environment : nullptr;
            ClassResolutionResult resolution =
                resolve_class_schema(source, class_reference, environment, package);
            if (!resolution.ok) {
                libuasset::Error failure = resolution.error;
                if (failure.message.empty()) {
                    failure.message = "Class schema resolution failed";
                }
                failure.section = GSection;
                failure.no_output = true;
                return set_error(error, failure);
            }
            if ((request->flags & UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE) != 0U) {
                const uasset_package* default_handle =
                    default_source->package != nullptr ? default_source->package : package;
                const libuasset::Package& default_package = default_handle->package;
                const std::int32_t default_class_reference =
                    default_package.exports.entries()[default_source->export_index].class_index;
                ClassResolutionResult default_class_resolution = resolve_class_schema(
                    default_package, default_class_reference, environment, default_handle);
                if (!default_class_resolution.ok) {
                    libuasset::Error failure = default_class_resolution.error;
                    if (failure.message.empty()) {
                        failure.message = "Default source export class schema resolution failed";
                    } else {
                        failure.message = "Default source export class schema resolution failed: " +
                                          failure.message;
                    }
                    failure.section = GSection;
                    failure.no_output = true;
                    return set_error(error, failure);
                }
                if (!class_schemas_compatible(resolution, default_class_resolution)) {
                    return request_error(
                        error, libuasset::ErrorCategory::invalid_argument,
                        "Default source export class identity or effective schema does not match "
                        "the target class schema");
                }
            }
            std::vector<const libuasset::Package*> node_packages;
            node_packages.reserve(resolution.node_sources.size());
            for (const libuasset::struct_schema_detail::SchemaPackageRef& node_source :
                 resolution.node_sources) {
                node_packages.push_back(node_source.package);
            }
            if (node_packages.size() != resolution.schema.nodes.size()) {
                return request_error(error, libuasset::ErrorCategory::malformed_property,
                                     "Resolved schema node provenance is incomplete");
            }
            std::vector<std::uint32_t> field_nodes;
            libuasset::Error tree_error;
            if (!collect_fields(resolution.schema, field_nodes, tree_error)) {
                tree_error.section = GSection;
                return set_error(error, tree_error);
            }
            uasset_schema_list local_schema;
            local_schema.nodes = std::move(resolution.schema.nodes);
            const SchemaNodeView schema_view{local_schema.nodes};

            const std::size_t field_count = field_nodes.size();
            std::vector<const uasset_class_property_field_override*> overrides(field_count,
                                                                               nullptr);
            for (std::uint32_t index = 0U; index < request->field_override_count; ++index) {
                const uasset_class_property_field_override& override =
                    request->field_overrides[index];
                if (override.field_index >= field_count) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Field override index is out of range", GSection);
                }
                if (overrides[override.field_index] != nullptr) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Duplicate field override record", GSection);
                }
                if ((override.flags & UASSET_CLASS_PROPERTY_FIELD_HAS_ARRAY_INDEX) != 0U) {
                    const std::int32_t array_dim =
                        local_schema.nodes[field_nodes[override.field_index]].info.array_dim;
                    if (override.array_index < 0 ||
                        (array_dim > 0 && override.array_index >= array_dim)) {
                        return tagged_error(
                            error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Field override ArrayIndex is outside the schema ArrayDim", GSection);
                    }
                }
                overrides[override.field_index] = &override;
            }

            std::vector<std::vector<std::uint8_t>> derived_defaults(field_count);
            std::vector<std::uint8_t> derived_present(field_count, 0U);
            if ((request->flags & UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE) != 0U) {
                const libuasset::Package& default_package =
                    default_source->package != nullptr ? default_source->package->package : source;
                std::vector<uasset_property_delta_field> source_fields;
                build_fields(field_nodes, overrides, derived_defaults, derived_present, false,
                             false, source_fields);
                uasset_property_delta_context source_context{};
                source_context.struct_size = sizeof(source_context);
                source_context.field_count = static_cast<std::uint32_t>(field_count);
                source_context.fields = source_fields.empty() ? nullptr : source_fields.data();
                source_context.save_context_flags = request->save_context_flags;
                source_context.flag_policy = request->flag_policy;
                PropertyDeltaInternalOptions source_options;
                source_options.schema_node_packages = &node_packages;
                source_options.allow_skipped_without_default = true;
                std::vector<std::optional<std::vector<std::uint8_t>>> source_matched;
                source_options.matched_tag_bytes = &source_matched;
                uasset_property_delta_result* source_result = nullptr;
                const uasset_status source_status = resolve_property_delta_boundary(
                    default_package, default_source->export_index, schema_view, &source_context,
                    source_options, &source_result, error);
                if (source_result != nullptr) {
                    uasset_property_delta_result_release(source_result);
                }
                if (source_status != UASSET_OK) {
                    return source_status;
                }
                for (std::size_t index = 0U; index < field_count && index < source_matched.size();
                     ++index) {
                    if (source_matched[index].has_value()) {
                        derived_defaults[index] = std::move(*source_matched[index]);
                        derived_present[index] = 1U;
                    }
                }
            }

            std::vector<uasset_property_delta_field> target_fields;
            build_fields(field_nodes, overrides, derived_defaults, derived_present, true, true,
                         target_fields);
            uasset_property_delta_context target_context{};
            target_context.struct_size = sizeof(target_context);
            target_context.field_count = static_cast<std::uint32_t>(field_count);
            target_context.fields = target_fields.empty() ? nullptr : target_fields.data();
            target_context.save_context_flags = request->save_context_flags;
            target_context.flag_policy = request->flag_policy;
            PropertyDeltaInternalOptions target_options;
            target_options.schema_node_packages = &node_packages;
            return resolve_property_delta_boundary(source, request->export_index, schema_view,
                                                   &target_context, target_options, out_result,
                                                   error);
        },
        GSection, "Unexpected class property resolution failure");
}
