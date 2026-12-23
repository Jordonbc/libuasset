#include "struct_schema_resolution.h"

#include <string>
#include <utility>

#include "native_object.h"
#include "package_object_class.h"
#include "package_tables.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "struct-schema-resolution";
constexpr const char* GScriptStructClassName = "ScriptStruct";
constexpr const char* GScriptStructPath = "/Script/CoreUObject.ScriptStruct";

/** Builds a non-success resolution result. */
StructSchemaResolution make_failure(StructSchemaResolutionStatus status, Error error) {
    StructSchemaResolution result;
    result.status = status;
    result.error = std::move(error);
    return result;
}

/** Returns true for error categories meaning the struct layout is unsupported. */
bool is_unsupported_category(ErrorCategory category) noexcept {
    switch (category) {
    case ErrorCategory::unsupported_version:
    case ErrorCategory::unsupported_cooked:
    case ErrorCategory::unsupported_segment:
    case ErrorCategory::unsupported_unversioned:
    case ErrorCategory::unsupported_container:
    case ErrorCategory::unsupported_text_format:
    case ErrorCategory::unsupported_compression:
    case ErrorCategory::unsupported_operation:
        return true;
    default:
        return false;
    }
}

} // namespace

StructSchemaResolution resolve_local_script_struct_schema(const Package& package,
                                                          std::int32_t object_reference) {
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(object_reference, export_count, import_count);
    if (!classified.valid) {
        return make_failure(
            StructSchemaResolutionStatus::out_of_range,
            make_error(ErrorCategory::malformed_structure,
                       "UScriptStruct package index " + std::to_string(object_reference) +
                           " is out of range for " + std::to_string(export_count) +
                           " exports and " + std::to_string(import_count) + " imports",
                       GSection));
    }
    if (classified.kind == PackageIndexKind::null_reference) {
        return make_failure(StructSchemaResolutionStatus::null_reference,
                            make_error(ErrorCategory::schema_unresolved,
                                       "UScriptStruct object reference is null", GSection));
    }
    if (classified.kind == PackageIndexKind::imported_reference) {
        return make_failure(
            StructSchemaResolutionStatus::imported_reference,
            make_error(ErrorCategory::schema_unresolved,
                       "UScriptStruct object reference is imported; package-local schema "
                       "resolution cannot resolve cross-package structs",
                       GSection));
    }
    if (classified.kind != PackageIndexKind::local_export || classified.resolved_index < 0) {
        return make_failure(StructSchemaResolutionStatus::out_of_range,
                            make_error(ErrorCategory::malformed_structure,
                                       "UScriptStruct package index " +
                                           std::to_string(object_reference) +
                                           " does not identify a local export",
                                       GSection));
    }

    const std::uint32_t export_index = static_cast<std::uint32_t>(classified.resolved_index);
    const ExportEntry& entry = package.exports.entries()[export_index];
    if (!is_exact_core_uobject_class(package, entry.class_index, GScriptStructClassName)) {
        Error error = make_error(ErrorCategory::schema_unresolved,
                                 "Local export " + std::to_string(export_index) +
                                     " is not an exact " + GScriptStructPath + " export",
                                 GSection);
        error.path = GScriptStructPath;
        StructSchemaResolution result =
            make_failure(StructSchemaResolutionStatus::not_script_struct, std::move(error));
        result.export_index = export_index;
        return result;
    }

    ValueResult<NativeObjectSnapshot> decoded =
        decode_native_object(package, export_index, nullptr, false);
    if (!decoded) {
        Error error = decoded.error();
        if (error.message.empty()) {
            error.message = "UScriptStruct schema decode failed";
        } else {
            error.message = "UScriptStruct schema decode failed: " + error.message;
        }
        if (error.section.empty()) {
            error.section = GSection;
        }
        const bool unsupported = is_unsupported_category(error.category);
        StructSchemaResolution result =
            make_failure(unsupported ? StructSchemaResolutionStatus::unsupported_layout
                                     : StructSchemaResolutionStatus::malformed,
                         std::move(error));
        result.export_index = export_index;
        return result;
    }
    if (decoded->info.has_schema_list == 0U) {
        StructSchemaResolution result = make_failure(
            StructSchemaResolutionStatus::malformed,
            make_error(ErrorCategory::malformed_property,
                       "UScriptStruct export did not yield a schema property list", GSection));
        result.export_index = export_index;
        return result;
    }
    if (decoded->info.super_struct != 0) {
        StructSchemaResolution result = make_failure(
            StructSchemaResolutionStatus::inherited_schema,
            make_error(ErrorCategory::schema_unresolved,
                       "UScriptStruct export " + std::to_string(export_index) +
                           " has a non-null SuperStruct; inherited struct fields are not "
                           "resolved by single-list package-local schema resolution",
                       GSection));
        result.export_index = export_index;
        return result;
    }

    StructSchemaResolution result;
    result.status = StructSchemaResolutionStatus::resolved;
    result.export_index = export_index;
    result.schema = std::move(decoded->schema);
    result.error.category = ErrorCategory::none;
    result.error.message.clear();
    return result;
}

} // namespace libuasset
