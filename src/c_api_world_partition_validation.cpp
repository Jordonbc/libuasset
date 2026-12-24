#include "libuasset/libuasset_world_partition_validation.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "c_api_owned_string.h"
#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_metadata.h"
#include "libuasset/libuasset_world_partition_registry.h"
#include "schema_match_struct_map.h"

/** Internal record of one referenced external package that the probe reported missing. */
struct lu_ofpa_external_package_missing_entry {
    /** Resolved external package path reported to the existence probe. */
    std::string path;
    /** Public reference source kind that first encountered the package. */
    std::uint32_t source_kind = 0U;
    /** Zero-based index within the source table for the first occurrence. */
    std::uint32_t source_index = 0U;
    /** Number of occurrences observed across all scanned reference sources. */
    std::uint32_t reference_count = 0U;
};

/** Internal ownership aggregate backing one public external package report handle. */
struct lu_ofpa_external_package_report {
    /** Aggregate counts and status flags returned by the report info accessor. */
    lu_ofpa_external_package_validation_info info{};
    /** Missing external packages in deterministic first-seen order. */
    std::vector<lu_ofpa_external_package_missing_entry> missing;
};

namespace {

using libuasset::c_api_detail::OwnedLuString;
using libuasset::c_api_detail::copy_c_string;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::schema_match_detail::fold_ascii;

constexpr const char* GSection = "ofpa-validation";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr const char* GWorldPartitionClassPath = "/Script/Engine.WorldPartition";
constexpr const char* GNoneName = "None";

/** Accumulates classified external package references during one validation scan. */
struct ExternalReferenceCollector {
    /** Package whose tables and actor descriptors are scanned. */
    const lu_package* package = nullptr;
    /** Unique referenced package entries in first-seen order. */
    std::vector<lu_ofpa_external_package_missing_entry> references;
    /** Maps each ASCII-folded referenced package path to its index in references. */
    std::map<std::string, std::size_t> by_path;
    /** Total occurrences counted across all scanned reference sources. */
    std::uint32_t total_reference_count = 0U;
};

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** True when a path is empty or the literal None FName text. */
bool is_empty_or_none(const std::string& path) noexcept {
    return path.empty() || path == GNoneName;
}

/** Extracts the package component before an object separator '.' or ':'. */
std::string package_component_from_path(std::string path) {
    const std::size_t dot = path.find('.');
    const std::size_t colon = path.find(':');
    std::size_t cut = std::string::npos;
    if (dot != std::string::npos)
        cut = dot;
    if (colon != std::string::npos && (cut == std::string::npos || colon < cut))
        cut = colon;
    if (cut != std::string::npos)
        path.resize(cut);
    return path;
}

/** Records one classified OFPA external actor package reference occurrence. */
lu_status record_external_reference(ExternalReferenceCollector& collector,
                                    const std::string& path, std::uint32_t source_kind,
                                    std::uint32_t source_index, lu_error* error) {
    if (is_empty_or_none(path))
        return LU_OK;
    OwnedLuString prefix;
    OwnedLuString base_filename;
    std::uint32_t kind = 0U;
    std::uint32_t scheme = 0U;
    std::uint8_t has_scheme = 0U;
    const lu_status classified = lu_ofpa_classify_package_path(
        path.c_str(), &kind, &scheme, &has_scheme, prefix.out(), base_filename.out(), error);
    if (classified == LU_ERROR_INVALID_ARGUMENT || classified == LU_ERROR_MALFORMED_STRUCTURE) {
        if (error != nullptr)
            lu_error_clear(error);
        return LU_OK;
    }
    if (classified != LU_OK)
        return classified;
    if (kind != LU_OFPA_PACKAGE_EXTERNAL_ACTORS && kind != LU_OFPA_PACKAGE_CONTENT_BUNDLE &&
        kind != LU_OFPA_PACKAGE_EDL)
        return LU_OK;

    ++collector.total_reference_count;
    const std::string folded_path = fold_ascii(path);
    const std::map<std::string, std::size_t>::iterator found = collector.by_path.find(folded_path);
    if (found != collector.by_path.end()) {
        ++collector.references[found->second].reference_count;
        return LU_OK;
    }
    lu_ofpa_external_package_missing_entry entry;
    entry.path = path;
    entry.source_kind = source_kind;
    entry.source_index = source_index;
    entry.reference_count = 1U;
    const std::size_t new_index = collector.references.size();
    collector.references.push_back(std::move(entry));
    collector.by_path.emplace(folded_path, new_index);
    return LU_OK;
}

/** Resolves one FName reference to its UTF-8 text. */
lu_status resolve_name_reference(const ExternalReferenceCollector& collector, lu_name_ref name,
                                 std::string& out_text, lu_error* error) {
    OwnedLuString resolved;
    const lu_status status = lu_package_resolve_name(
        const_cast<lu_package*>(collector.package), name, resolved.out(), error);
    if (status != LU_OK)
        return status;
    out_text.clear();
    const lu_string& resolved_value = resolved.value();
    if (resolved_value.data != nullptr)
        out_text.assign(resolved_value.data, resolved_value.length);
    return LU_OK;
}

/** Resolves an FName reference and records it as a candidate package path. */
lu_status record_name_reference(ExternalReferenceCollector& collector, lu_name_ref name,
                                std::uint32_t source_kind, std::uint32_t source_index,
                                lu_error* error) {
    std::string path;
    const lu_status status = resolve_name_reference(collector, name, path, error);
    if (status != LU_OK)
        return status;
    return record_external_reference(collector, path, source_kind, source_index, error);
}

/** Resolves an FName to its package component and records it as a candidate path. */
lu_status record_package_name_reference(ExternalReferenceCollector& collector, lu_name_ref name,
                                        std::uint32_t source_kind, std::uint32_t source_index,
                                        lu_error* error) {
    std::string path;
    const lu_status status = resolve_name_reference(collector, name, path, error);
    if (status != LU_OK)
        return status;
    return record_external_reference(collector, package_component_from_path(std::move(path)),
                                     source_kind, source_index, error);
}

/** Extracts the package component from one package-local soft object path. */
lu_status soft_object_path_package(const lu_package* package, std::uint32_t index,
                                   std::string& out_package, lu_error* error) {
    out_package.clear();
    const libuasset::Package& internal = package->package;
    if (index >= internal.soft_object_paths.entries.size())
        return fail(error, LU_ERROR_INVALID_ARGUMENT, "Soft object path index is out of range");
    const libuasset::SoftObjectPath& path = internal.soft_object_paths.entries[index];
    if (path.variant == libuasset::SoftObjectPath::Variant::modern_direct) {
        if (internal.names.is_none(path.package_name))
            return LU_OK;
        libuasset::ValueResult<std::string> resolved =
            libuasset::resolve_name_ref(internal, path.package_name);
        if (!resolved)
            return set_error(error, resolved.error());
        out_package = package_component_from_path(std::move(*resolved));
        return LU_OK;
    }
    if (path.variant == libuasset::SoftObjectPath::Variant::legacy_fname_fstring) {
        if (internal.names.is_none(path.legacy_asset_path))
            return LU_OK;
        libuasset::ValueResult<std::string> resolved =
            libuasset::resolve_name_ref(internal, path.legacy_asset_path);
        if (!resolved)
            return set_error(error, resolved.error());
        out_package = package_component_from_path(std::move(*resolved));
        return LU_OK;
    }
    out_package = package_component_from_path(path.legacy_full_path.to_utf8());
    return LU_OK;
}

/** Resolves the containing package name for one import package index. */
lu_status resolve_import_containing_package(const libuasset::Package& package,
                                            std::uint32_t import_index, std::string& out_package,
                                            lu_error* error) {
    out_package.clear();
    const std::size_t import_count = package.imports.entries().size();
    if (import_index >= import_count)
        return fail(error, LU_ERROR_MALFORMED_STRUCTURE,
                    "Import index is outside import table bounds");
    const std::size_t export_count = package.exports.entries().size();
    std::set<std::int64_t> visited;
    std::int64_t current = -static_cast<std::int64_t>(import_index) - 1;
    while (current < 0) {
        const std::size_t index = static_cast<std::size_t>(-current - 1);
        if (index >= import_count)
            return fail(error, LU_ERROR_MALFORMED_STRUCTURE, "Import outer chain is out of range");
        if (!visited.insert(current).second)
            return fail(error, LU_ERROR_MALFORMED_STRUCTURE, "Import outer chain cycles");
        const libuasset::ImportEntry& entry = package.imports.entries()[index];
        if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
            libuasset::ValueResult<std::string> name =
                libuasset::resolve_name_ref(package, entry.package_name);
            if (!name)
                return set_error(error, name.error());
            out_package = std::move(*name);
            return LU_OK;
        }
        if (entry.outer_index == 0) {
            libuasset::ValueResult<std::string> name =
                libuasset::resolve_name_ref(package, entry.object_name);
            if (!name)
                return set_error(error, name.error());
            out_package = std::move(*name);
            return LU_OK;
        }
        current = entry.outer_index;
    }
    if (current > 0 && static_cast<std::uint64_t>(current) > export_count) {
        return fail(error, LU_ERROR_MALFORMED_STRUCTURE,
                    "Import outer chain export link is out of range");
    }
    // An import nested under a local export has no external package dependency.
    return LU_OK;
}

/** Scans import table entries through their resolved containing package. */
lu_status scan_imports(ExternalReferenceCollector& collector, lu_error* error) {
    const libuasset::Package& internal = collector.package->package;
    const std::uint32_t count = static_cast<std::uint32_t>(internal.imports.entries().size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::string package_path;
        const lu_status resolve_status =
            resolve_import_containing_package(internal, index, package_path, error);
        if (resolve_status != LU_OK)
            return resolve_status;
        const lu_status record_status = record_external_reference(
            collector, package_path, LU_OFPA_EXTERNAL_REFERENCE_IMPORT_TABLE, index, error);
        if (record_status != LU_OK)
            return record_status;
    }
    return LU_OK;
}

/** Scans soft package reference declaration names. */
lu_status scan_soft_package_references(ExternalReferenceCollector& collector, lu_error* error) {
    lu_package* package = const_cast<lu_package*>(collector.package);
    const std::uint32_t count = static_cast<std::uint32_t>(
        collector.package->package.soft_package_references.references.size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        lu_name_ref name{0U, 0U};
        lu_status status = lu_package_get_soft_package_reference(package, index, &name, error);
        if (status != LU_OK)
            return status;
        status = record_name_reference(collector, name,
                                       LU_OFPA_EXTERNAL_REFERENCE_SOFT_PACKAGE_REFERENCE, index,
                                       error);
        if (status != LU_OK)
            return status;
    }
    return LU_OK;
}

/** Scans package soft object path table package components. */
lu_status scan_soft_object_paths(ExternalReferenceCollector& collector, lu_error* error) {
    const std::uint32_t count =
        static_cast<std::uint32_t>(collector.package->package.soft_object_paths.entries.size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::string package_path;
        lu_status status = soft_object_path_package(collector.package, index, package_path, error);
        if (status != LU_OK)
            return status;
        status = record_external_reference(
            collector, package_path, LU_OFPA_EXTERNAL_REFERENCE_SOFT_OBJECT_PATH, index, error);
        if (status != LU_OK)
            return status;
    }
    return LU_OK;
}

/** True when all descriptor-required gate streams are present. */
bool has_descriptor_gate_streams(const lu_world_partition_versions& versions) noexcept {
    return versions.has_fortnite_main != 0U && versions.has_fortnite_season != 0U &&
           versions.has_ue5_release != 0U && versions.has_ue5_main != 0U;
}

/** Records descriptor package fields for one decoded actor descriptor. */
lu_status record_descriptor_references(ExternalReferenceCollector& collector,
                                      const lu_wp_actor_descriptor_info& info,
                                      std::uint32_t source_index, lu_error* error) {
    if (info.has_actor_package != 0U) {
        const lu_status status =
            record_name_reference(collector, info.actor_package,
                                  LU_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR, source_index, error);
        if (status != LU_OK)
            return status;
    }
    if (info.has_actor_path != 0U) {
        lu_status status = LU_OK;
        if (info.actor_path_is_soft_path != 0U) {
            if (info.actor_path_soft.has_package_name != 0U) {
                status = record_name_reference(
                    collector, info.actor_path_soft.package_name,
                    LU_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR, source_index, error);
            }
        } else {
            status = record_package_name_reference(collector, info.actor_path_name,
                                                   LU_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR,
                                                   source_index, error);
        }
        if (status != LU_OK)
            return status;
    }
    if (info.has_hlod_layer != 0U) {
        lu_status status = LU_OK;
        if (info.hlod_layer_is_soft_path != 0U) {
            if (info.hlod_layer_soft.has_package_name != 0U) {
                status = record_name_reference(
                    collector, info.hlod_layer_soft.package_name,
                    LU_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR, source_index, error);
            }
        } else {
            status = record_package_name_reference(collector, info.hlod_layer_name,
                                                   LU_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR,
                                                   source_index, error);
        }
        if (status != LU_OK)
            return status;
    }
    if (info.has_external_data_layer_asset != 0U &&
        info.external_data_layer_asset.has_package_name != 0U) {
        const lu_status status = record_name_reference(
            collector, info.external_data_layer_asset.package_name,
            LU_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR, source_index, error);
        if (status != LU_OK)
            return status;
    }
    return LU_OK;
}

/** Scans package-local actor metadata descriptors for OFPA references. */
lu_status scan_actor_descriptors(ExternalReferenceCollector& collector,
                                 const lu_world_partition_versions* versions, lu_error* error) {
    lu_actor_registry_discovery* raw_discovery = nullptr;
    lu_status status = lu_package_discover_actor_registry_metadata(
        collector.package, &raw_discovery, error);
    if (status != LU_OK)
        return status;
    using DiscoveryOwner = std::unique_ptr<lu_actor_registry_discovery,
                                           void (*)(lu_actor_registry_discovery*)>;
    const DiscoveryOwner discovery(raw_discovery, &lu_actor_registry_discovery_release);
    const std::uint32_t count = lu_actor_registry_discovery_match_count(discovery.get());
    using MetadataOwner = std::unique_ptr<lu_actor_metadata, void (*)(lu_actor_metadata*)>;
    using DescriptorOwner =
        std::unique_ptr<lu_wp_actor_descriptor, void (*)(lu_wp_actor_descriptor*)>;
    for (std::uint32_t match_index = 0U; match_index < count; ++match_index) {
        lu_actor_registry_match_info match_info;
        std::memset(&match_info, 0, sizeof(match_info));
        lu_actor_metadata* raw_metadata = nullptr;
        status = lu_actor_registry_discovery_get_match(discovery.get(), match_index, &match_info,
                                                       nullptr, &raw_metadata, nullptr, error);
        if (status != LU_OK)
            return status;
        const MetadataOwner metadata(raw_metadata, &lu_actor_metadata_release);
        if (metadata == nullptr)
            continue;
        const std::uint8_t* descriptor_data = nullptr;
        std::size_t descriptor_size = 0U;
        status = lu_actor_metadata_get_descriptor(metadata.get(), &descriptor_data,
                                                  &descriptor_size, error);
        if (status != LU_OK)
            return status;
        lu_world_partition_versions resolved;
        std::memset(&resolved, 0, sizeof(resolved));
        const lu_world_partition_versions* effective = versions;
        if (effective == nullptr) {
            std::uint8_t complete = 0U;
            status = lu_actor_metadata_resolve_wp_versions(metadata.get(), &resolved, &complete,
                                                           error);
            if (status != LU_OK)
                return status;
            if (!has_descriptor_gate_streams(resolved))
                continue;
            effective = &resolved;
        }
        lu_wp_actor_descriptor* raw_descriptor = nullptr;
        std::size_t consumed = 0U;
        status = lu_package_decode_world_partition_actor_descriptor(
            collector.package, descriptor_data, descriptor_size, effective, &raw_descriptor,
            &consumed, error);
        if (status != LU_OK)
            return status;
        const DescriptorOwner descriptor(raw_descriptor, &lu_wp_actor_descriptor_release);
        lu_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        status = lu_wp_actor_descriptor_get_info(descriptor.get(), &info, error);
        if (status != LU_OK)
            return status;
        status = record_descriptor_references(collector, info, match_info.object_index, error);
        if (status != LU_OK)
            return status;
    }
    return LU_OK;
}

/** Normalizes a probe callback failure without allocating or losing diagnostics. */
lu_status normalize_probe_failure(lu_error* error, lu_status status) noexcept {
    if (error == nullptr)
        return status;
    error->struct_size = static_cast<std::uint32_t>(sizeof(lu_error));
    error->code = status;
    error->severity = LU_SEVERITY_ERROR;
    if (error->category[0] == '\0')
        copy_c_string(error->category, sizeof(error->category), lu_status_name(status));
    if (error->message[0] == '\0')
        copy_c_string(error->message, sizeof(error->message),
                      "External package existence probe failed");
    if (error->section[0] == '\0')
        copy_c_string(error->section, sizeof(error->section), GSection);
    error->no_output = 1U;
    return status;
}

/** True when two output byte ranges overlap. */
bool output_ranges_overlap(const void* first, std::size_t first_size, const void* second,
                           std::size_t second_size) noexcept {
    const std::uintptr_t first_begin = reinterpret_cast<std::uintptr_t>(first);
    const std::uintptr_t second_begin = reinterpret_cast<std::uintptr_t>(second);
    return first_begin < second_begin + second_size && second_begin < first_begin + first_size;
}

/** True when an export resolves to the exact expected class path. */
lu_status export_matches_class(lu_package* package, std::uint32_t export_index,
                               const char* expected_path, bool& matches, lu_error* error) {
    matches = false;
    lu_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    lu_status status = lu_package_get_export(package, export_index, &entry, error);
    if (status != LU_OK)
        return status;
    lu_string class_path = {nullptr, 0U};
    status = lu_package_resolve_reference(package, entry.class_index, &class_path, error);
    if (status != LU_OK)
        return status;
    const char* text = class_path.data != nullptr ? class_path.data : "";
    std::uint8_t equal = 0U;
    status = lu_object_paths_equal(text, expected_path, &equal, error);
    lu_string_release(&class_path);
    if (status != LU_OK)
        return status;
    matches = equal != 0U;
    return LU_OK;
}

} // namespace

lu_status lu_package_validate_ofpa_package_metadata(const lu_package* package,
                                                    const lu_world_partition_versions* versions,
                                                    lu_ofpa_package_validation* out,
                                                    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            if (versions != nullptr && versions->struct_size != 0U &&
                versions->struct_size < sizeof(lu_world_partition_versions))
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Versions struct_size is too small");

            lu_package_info info;
            std::memset(&info, 0, sizeof(info));
            lu_status status = lu_package_get_info(const_cast<lu_package*>(package), &info, error);
            if (status != LU_OK)
                return status;
            lu_package_details details;
            std::memset(&details, 0, sizeof(details));
            status = lu_package_get_details(const_cast<lu_package*>(package), &details, error);
            if (status != LU_OK)
                return status;

            lu_ofpa_package_validation result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.export_count = info.export_count;
            result.contains_map = details.contains_map;
            result.contains_map_data = details.contains_map_data;
            result.has_world_tile = details.has_world_tile;
            result.external_package_existence_unverified = 1U;

            for (std::uint32_t export_index = 0U; export_index < info.export_count;
                 ++export_index) {
                bool is_world = false;
                status = export_matches_class(const_cast<lu_package*>(package), export_index,
                                              GWorldClassPath, is_world, error);
                if (status != LU_OK)
                    return status;
                if (is_world)
                    ++result.world_export_count;
                bool is_world_partition = false;
                status = export_matches_class(const_cast<lu_package*>(package), export_index,
                                              GWorldPartitionClassPath, is_world_partition, error);
                if (status != LU_OK)
                    return status;
                if (is_world_partition)
                    ++result.world_partition_export_count;
            }
            result.has_world_export = result.world_export_count != 0U ? 1U : 0U;
            result.has_world_partition_export = result.world_partition_export_count != 0U ? 1U : 0U;

            lu_string package_name = {nullptr, 0U};
            status =
                lu_package_get_package_name(const_cast<lu_package*>(package), &package_name, error);
            if (status != LU_OK)
                return status;
            std::string package_path;
            if (package_name.data != nullptr)
                package_path.assign(package_name.data, package_name.length);
            lu_string_release(&package_name);

            lu_string prefix = {nullptr, 0U};
            lu_string base_filename = {nullptr, 0U};
            const lu_status classify_status = lu_ofpa_classify_package_path(
                package_path.c_str(), &result.package_path_kind, &result.package_path_scheme,
                &result.package_path_has_scheme, &prefix, &base_filename, error);
            bool package_path_malformed = false;
            if (classify_status == LU_OK) {
                result.package_path_is_ofpa = 1U;
            } else if (classify_status == LU_ERROR_INVALID_ARGUMENT) {
                /* Ordinary non-OFPA package paths are not an error. */
                result.package_path_kind = LU_OFPA_PACKAGE_NONE;
                result.package_path_scheme = 0U;
                result.package_path_has_scheme = 0U;
                if (error != nullptr)
                    lu_error_clear(error);
            } else if (classify_status == LU_ERROR_MALFORMED_STRUCTURE) {
                package_path_malformed = true;
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH;
                if (error != nullptr)
                    lu_error_clear(error);
            } else {
                lu_string_release(&prefix);
                lu_string_release(&base_filename);
                return classify_status;
            }
            lu_string_release(&prefix);
            lu_string_release(&base_filename);

            lu_string class_path = {nullptr, 0U};
            lu_actor_metadata* metadata = nullptr;
            std::uint8_t metadata_found = 0U;
            std::uint32_t metadata_object_index = 0U;
            status = lu_package_find_actor_registry_metadata(
                package, &metadata_found, &metadata_object_index, &class_path, &metadata, error);
            if (status != LU_OK) {
                lu_string_release(&class_path);
                lu_actor_metadata_release(metadata);
                return status;
            }
            if (metadata_found != 0U) {
                result.has_actor_registry_metadata = 1U;
                result.actor_registry_object_index = metadata_object_index;
                lu_actor_registry_metadata_validation validation;
                std::memset(&validation, 0, sizeof(validation));
                status = lu_package_validate_actor_registry_metadata(package, metadata_object_index,
                                                                     versions, &validation, error);
                if (status != LU_OK) {
                    lu_string_release(&class_path);
                    lu_actor_metadata_release(metadata);
                    return status;
                }
                result.actor_metadata_version_count = validation.version_count;
                result.actor_metadata_known_version_count = validation.known_version_count;
                result.actor_metadata_unknown_version_count = validation.unknown_version_count;
                result.actor_metadata_historical_gate_count = validation.historical_gate_count;
                result.descriptor_size = validation.descriptor_size;
                result.actor_registry_opaque_required = validation.opaque_required;
                result.actor_registry_consistency_checked = validation.consistency_checked;
                result.actor_registry_class_matches_base = validation.class_path_matches_base_class;
                result.actor_registry_class_matches_native =
                    validation.class_path_matches_native_class;
                result.actor_registry_has_class_fields = validation.has_descriptor_class_fields;
            }
            lu_string_release(&class_path);
            lu_actor_metadata_release(metadata);

            if (result.contains_map != 0U && result.world_export_count == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_MAP_FLAG_WITHOUT_WORLD_EXPORT;
            if (result.world_export_count != 0U && result.contains_map == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_WORLD_EXPORT_WITHOUT_MAP_FLAG;
            if (result.has_world_tile != 0U && result.contains_map == 0U &&
                result.contains_map_data == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_WORLD_TILE_WITHOUT_MAP_FLAG;
            if (result.world_partition_export_count != 0U && result.contains_map == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_WORLD_PARTITION_WITHOUT_MAP_FLAG;
            if (result.has_actor_registry_metadata != 0U && result.package_path_is_ofpa == 0U &&
                !package_path_malformed)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_ACTOR_REGISTRY_NOT_ON_OFPA_PACKAGE;
            const bool ofpa_actor_kind =
                result.package_path_is_ofpa != 0U &&
                result.package_path_kind != LU_OFPA_PACKAGE_EXTERNAL_OBJECTS;
            if (ofpa_actor_kind && result.has_actor_registry_metadata == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_OFPA_PACKAGE_WITHOUT_ACTOR_REGISTRY;
            if (result.actor_registry_consistency_checked != 0U &&
                result.actor_registry_has_class_fields != 0U &&
                result.actor_registry_class_matches_base == 0U &&
                result.actor_registry_class_matches_native == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_ACTOR_CLASS_PATH_MISMATCH;

            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected OFPA package metadata validation failure");
}

lu_status lu_package_validate_ofpa_external_packages(
    const lu_package* package, const lu_world_partition_versions* versions,
    lu_ofpa_external_package_exists_fn exists, void* user_data,
    lu_ofpa_external_package_report** out_report, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || exists == nullptr || out_report == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, existence probe and report output are required");
            if (versions != nullptr && versions->struct_size != 0U &&
                versions->struct_size < sizeof(lu_world_partition_versions))
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Versions struct_size is too small");

            ExternalReferenceCollector collector;
            collector.package = package;
            lu_status status = scan_imports(collector, error);
            if (status != LU_OK)
                return status;
            status = scan_soft_package_references(collector, error);
            if (status != LU_OK)
                return status;
            status = scan_soft_object_paths(collector, error);
            if (status != LU_OK)
                return status;
            status = scan_actor_descriptors(collector, versions, error);
            if (status != LU_OK)
                return status;

            std::unique_ptr<lu_ofpa_external_package_report> report =
                std::make_unique<lu_ofpa_external_package_report>();
            report->info.struct_size = sizeof(report->info);
            report->info.total_reference_count = collector.total_reference_count;
            report->info.unique_package_count =
                static_cast<std::uint32_t>(collector.references.size());
            for (const lu_ofpa_external_package_missing_entry& reference : collector.references) {
                std::uint8_t exists_value = 0U;
                status = exists(user_data, reference.path.c_str(), &exists_value, error);
                if (status != LU_OK)
                    return normalize_probe_failure(error, status);
                if (exists_value != 0U) {
                    ++report->info.existing_package_count;
                    continue;
                }
                report->missing.push_back(reference);
                ++report->info.missing_package_count;
            }
            if (!collector.references.empty())
                report->info.callback_invoked = 1U;
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected OFPA external package validation failure");
}

namespace libuasset::c_api_detail {

/**
 * Collects OFPA external package references from one decoded descriptor info.
 *
 * Internal helper used to verify descriptor reference extraction directly from
 * a field snapshot without requiring a payload that triggers every gate branch.
 *
 * @param package Package supplying name resolution.
 * @param info Decoded descriptor field snapshot to inspect.
 * @param out_report Receives owned report on success.
 * @param error Optional error output.
 * @return LU_OK or a validation error status.
 */
lu_status collect_ofpa_descriptor_references(const lu_package* package,
                                             const lu_wp_actor_descriptor_info* info,
                                             lu_ofpa_external_package_report** out_report,
                                             lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || info == nullptr || out_report == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, descriptor info and report output are required");
            ExternalReferenceCollector collector;
            collector.package = package;
            const lu_status status = record_descriptor_references(collector, *info, 0U, error);
            if (status != LU_OK)
                return status;
            std::unique_ptr<lu_ofpa_external_package_report> report =
                std::make_unique<lu_ofpa_external_package_report>();
            report->info.struct_size = sizeof(report->info);
            report->info.total_reference_count = collector.total_reference_count;
            report->info.unique_package_count =
                static_cast<std::uint32_t>(collector.references.size());
            report->info.missing_package_count = report->info.unique_package_count;
            report->missing = std::move(collector.references);
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected OFPA descriptor reference collection failure");
}

} // namespace libuasset::c_api_detail

lu_status lu_ofpa_external_package_report_get_info(
    const lu_ofpa_external_package_report* report,
    lu_ofpa_external_package_validation_info* out_info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Report and info output are required");
            *out_info = report->info;
            out_info->struct_size = sizeof(*out_info);
            return LU_OK;
        },
        GSection, "Unexpected OFPA external package report info read failure");
}

uint32_t lu_ofpa_external_package_report_missing_count(
    const lu_ofpa_external_package_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->missing.size());
}

lu_status lu_ofpa_external_package_report_get_missing(
    const lu_ofpa_external_package_report* report, uint32_t index,
    lu_ofpa_external_package_missing_info* out_info, lu_string* out_package_path,
    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr || out_package_path == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Report, missing entry output and path output are required");
            if (output_ranges_overlap(out_info, sizeof(*out_info), out_package_path,
                                      sizeof(*out_package_path)))
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Missing entry info and path outputs must not overlap");
            if (index >= report->missing.size())
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Missing external package index is out of range");
            const lu_ofpa_external_package_missing_entry& entry = report->missing[index];
            lu_string path = {nullptr, 0U};
            const lu_status status = make_lu_string(entry.path, &path, error);
            if (status != LU_OK)
                return status;
            lu_ofpa_external_package_missing_info info;
            std::memset(&info, 0, sizeof(info));
            info.struct_size = sizeof(info);
            info.source_kind = entry.source_kind;
            info.source_index = entry.source_index;
            info.reference_count = entry.reference_count;
            *out_info = info;
            *out_package_path = path;
            return LU_OK;
        },
        GSection, "Unexpected OFPA external package missing entry read failure");
}

void lu_ofpa_external_package_report_release(lu_ofpa_external_package_report* report) {
    delete report;
}
