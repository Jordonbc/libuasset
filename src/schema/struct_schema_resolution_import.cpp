// SPDX-License-Identifier: MPL-2.0

#include "schema/struct_schema_resolution_internal.h"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "package/package.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "package/package_util.h"

namespace libuasset::struct_schema_detail {
namespace {

/** Returns the owning package path used when an import chain has no package import. */
std::string owning_package_path(const Package& package, const SchemaPackageRef& current) {
    if (!current.path.empty()) {
        return current.path;
    }
    if (!package.summary.package_name.is_semantically_empty()) {
        return package.summary.package_name.to_utf8();
    }
    return {};
}

/** Resolves the package path and exact object path of one imported package index. */
ResolvedReference resolve_import_reference(const Package& package,
                                           const SchemaPackageRef& current_package,
                                           std::int32_t object_reference,
                                           const SchemaResolutionEnvironment& environment) {
    ResolvedReference failure;
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index_for(package, object_reference);
    if (!classified.valid) {
        failure.status = StructSchemaResolutionStatus::out_of_range;
        failure.error =
            make_error(ErrorCategory::malformed_structure,
                       "UScriptStruct package index " + std::to_string(object_reference) +
                           " is out of range for " + std::to_string(export_count) +
                           " exports and " + std::to_string(import_count) + " imports",
                       GSection);
        return failure;
    }
    if (classified.kind != PackageIndexKind::imported_reference) {
        failure.status = StructSchemaResolutionStatus::import_chain_malformed;
        failure.error = unresolved_error("Struct reference does not identify an import");
        return failure;
    }

    std::vector<std::string> names;
    std::string package_path;
    bool package_segment_from_import = false;
    std::set<std::int32_t> visited;
    std::int32_t current = object_reference;
    while (current != 0) {
        if (!visited.insert(current).second) {
            failure.status = StructSchemaResolutionStatus::import_chain_cycle;
            failure.error = unresolved_error("Import outer chain contains a cycle");
            return failure;
        }
        if (visited.size() > GMaxImportChainDepth) {
            failure.status = StructSchemaResolutionStatus::import_chain_malformed;
            failure.error = unresolved_error("Import outer chain exceeds supported depth");
            failure.error.limit = std::to_string(GMaxImportChainDepth);
            return failure;
        }
        if (current < 0) {
            const std::size_t index =
                static_cast<std::size_t>(-static_cast<std::int64_t>(current) - 1);
            if (index >= package.imports.entries().size()) {
                failure.status = StructSchemaResolutionStatus::import_chain_malformed;
                failure.error = unresolved_error("Import outer chain is out of range");
                return failure;
            }
            const ImportEntry& entry = package.imports.entries()[index];
            const ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
            if (!name) {
                failure.status = StructSchemaResolutionStatus::import_chain_malformed;
                failure.error = name.error();
                return failure;
            }
            if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
                if (!package_segment_from_import) {
                    const ValueResult<std::string> explicit_package =
                        resolve_name_ref(package, entry.package_name);
                    if (!explicit_package) {
                        failure.status = StructSchemaResolutionStatus::import_chain_malformed;
                        failure.error = explicit_package.error();
                        return failure;
                    }
                    package_path = *explicit_package;
                    package_segment_from_import = true;
                }
                names.push_back(*name);
                current = entry.outer_index;
            } else if (entry.outer_index == 0) {
                if (!package_segment_from_import) {
                    package_path = *name;
                    package_segment_from_import = true;
                }
                current = 0;
            } else {
                names.push_back(*name);
                current = entry.outer_index;
            }
        } else {
            const std::size_t index = static_cast<std::size_t>(current - 1);
            if (index >= package.exports.entries().size()) {
                failure.status = StructSchemaResolutionStatus::import_chain_malformed;
                failure.error = unresolved_error("Import chain export outer is out of range");
                return failure;
            }
            const ExportEntry& entry = package.exports.entries()[index];
            const ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
            if (!name) {
                failure.status = StructSchemaResolutionStatus::import_chain_malformed;
                failure.error = name.error();
                return failure;
            }
            names.push_back(*name);
            current = entry.outer_index;
        }
    }
    if (!package_segment_from_import) {
        package_path = owning_package_path(package, current_package);
    }
    if (names.empty()) {
        failure.status = StructSchemaResolutionStatus::import_chain_malformed;
        failure.error = unresolved_error("Import chain does not identify a package object");
        return failure;
    }
    if (package_path.empty()) {
        failure.status = StructSchemaResolutionStatus::package_missing;
        failure.error = make_error(
            ErrorCategory::schema_unresolved,
            "Import chain does not resolve to a package path for '" + names.back() + "'", GSection);
        failure.error.path = names.back();
        return failure;
    }

    std::string object_path = package_path;
    object_path.push_back('.');
    for (std::size_t index = names.size(); index > 0U; --index) {
        if (index != names.size()) {
            object_path.push_back(':');
        }
        object_path += names[index - 1U];
    }

    const RegisteredSchemaPackage* registered = environment.find_schema_package(package_path);
    if (registered == nullptr || registered->package == nullptr) {
        failure.status = StructSchemaResolutionStatus::package_missing;
        failure.error = make_error(ErrorCategory::schema_unresolved,
                                   "Imported schema package '" + package_path + "' needed for '" +
                                       object_path + "' is not registered",
                                   GSection);
        failure.error.path = package_path;
        return failure;
    }

    std::size_t matches = 0U;
    std::uint32_t found_export = 0U;
    for (std::uint32_t export_index = 0U;
         export_index < registered->package->exports.entries().size(); ++export_index) {
        const ValueResult<std::string> export_path = resolve_object_path(
            *registered->package, static_cast<std::int32_t>(export_index + 1U), registered->path);
        if (!export_path) {
            failure.status = StructSchemaResolutionStatus::malformed;
            failure.error = export_path.error();
            if (failure.error.section.empty()) {
                failure.error.section = GSection;
            }
            failure.error.path = object_path;
            return failure;
        }
        if (object_paths_equal(*export_path, object_path)) {
            ++matches;
            found_export = export_index;
        }
    }
    if (matches == 0U) {
        failure.status = StructSchemaResolutionStatus::export_missing;
        failure.error =
            make_error(ErrorCategory::schema_unresolved,
                       "Imported schema object '" + object_path +
                           "' was not found in registered package '" + registered->path + "'",
                       GSection);
        failure.error.path = object_path;
        return failure;
    }
    if (matches > 1U) {
        failure.status = StructSchemaResolutionStatus::export_ambiguous;
        failure.error = make_error(ErrorCategory::schema_unresolved,
                                   "Imported schema object '" + object_path + "' matches " +
                                       std::to_string(matches) +
                                       " exports in registered package '" + registered->path + "'",
                                   GSection);
        failure.error.path = object_path;
        return failure;
    }

    ResolvedReference result;
    result.ok = true;
    result.package.id = registered->id;
    result.package.package = registered->package;
    result.package.path = registered->path;
    result.package.handle = registered->handle;
    result.export_index = found_export;
    return result;
}

} // namespace

ResolvedReference resolve_reference(const Package& package, const SchemaPackageRef& current,
                                    std::int32_t object_reference,
                                    const SchemaResolutionEnvironment* environment) {
    ResolvedReference failure;
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index_for(package, object_reference);
    if (!classified.valid) {
        failure.status = StructSchemaResolutionStatus::out_of_range;
        failure.error =
            make_error(ErrorCategory::malformed_structure,
                       "UScriptStruct package index " + std::to_string(object_reference) +
                           " is out of range for " + std::to_string(export_count) +
                           " exports and " + std::to_string(import_count) + " imports",
                       GSection);
        return failure;
    }
    if (classified.kind == PackageIndexKind::null_reference) {
        failure.status = StructSchemaResolutionStatus::null_reference;
        failure.error = make_error(ErrorCategory::schema_unresolved,
                                   "UScriptStruct object reference is null", GSection);
        return failure;
    }
    if (classified.kind == PackageIndexKind::imported_reference) {
        if (environment == nullptr) {
            failure.status = StructSchemaResolutionStatus::imported_reference;
            failure.error = make_error(ErrorCategory::schema_unresolved,
                                       "UScriptStruct object reference is imported; package-local "
                                       "schema resolution cannot resolve cross-package structs",
                                       GSection);
            return failure;
        }
        return resolve_import_reference(package, current, object_reference, *environment);
    }
    if (classified.kind != PackageIndexKind::local_export || classified.resolved_index < 0) {
        failure.status = StructSchemaResolutionStatus::out_of_range;
        failure.error =
            make_error(ErrorCategory::malformed_structure,
                       "UScriptStruct package index " + std::to_string(object_reference) +
                           " does not identify a local export",
                       GSection);
        return failure;
    }
    ResolvedReference result;
    result.ok = true;
    result.package = current;
    result.export_index = static_cast<std::uint32_t>(classified.resolved_index);
    return result;
}

} // namespace libuasset::struct_schema_detail
