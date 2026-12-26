#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/world/world_partition_validation.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/world/world_partition_validation_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "schema/schema_match_struct_map.h"
#include "world/world_partition_validation.h"
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/world/world_partition_registry.h>

/** Internal record of one referenced external package that the probe reported missing. */
struct uasset_ofpa_external_package_missing_entry {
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
struct uasset_ofpa_external_package_report {
    /** Aggregate counts and status flags returned by the report info accessor. */
    uasset_ofpa_external_package_validation_info info{};
    /** Missing external packages in deterministic first-seen order. */
    std::vector<uasset_ofpa_external_package_missing_entry> missing;
};

namespace {

using libuasset::package_component_from_path;
using libuasset::c_api_detail::ActorDescriptorRecord;
using libuasset::c_api_detail::ActorDescriptorScan;
using libuasset::c_api_detail::copy_c_string;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::OwnedUassetString;
using libuasset::c_api_detail::resolve_name_text;
using libuasset::c_api_detail::scan_package_actor_descriptors;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::c_api_detail::translate_world_partition_versions;
using libuasset::schema_match_detail::fold_ascii;

constexpr const char* GSection = "ofpa-validation";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr const char* GWorldPartitionClassPath = "/Script/Engine.WorldPartition";
constexpr const char* GNoneName = "None";

/** Translates one public name reference into the private record. */
libuasset::NameRef from_public_name(const uasset_name_ref& name) noexcept {
    return libuasset::NameRef{name.index, name.number};
}

/** Translates one public asset-path reference into the private record. */
libuasset::WpAssetPathRef from_public_asset_path(const uasset_wp_asset_path_ref& path) noexcept {
    libuasset::WpAssetPathRef out;
    out.package_name = from_public_name(path.package_name);
    out.asset_name = from_public_name(path.asset_name);
    out.has_package_name = path.has_package_name != 0U;
    return out;
}

/** Translates one public soft-path reference into the private record. */
libuasset::WpSoftPathRef from_public_soft_path(const uasset_wp_soft_path_ref& path) noexcept {
    libuasset::WpSoftPathRef out;
    out.package_name = from_public_name(path.package_name);
    out.asset_name = from_public_name(path.asset_name);
    out.present = path.present != 0U;
    out.has_package_name = path.has_package_name != 0U;
    out.has_asset_name = path.has_asset_name != 0U;
    return out;
}

/** Translates one public relative-bounds record into the private record. */
libuasset::WpRelativeBounds
from_public_relative_bounds(const uasset_wp_relative_bounds& bounds) noexcept {
    libuasset::WpRelativeBounds out;
    for (std::size_t index = 0U; index < 3U; ++index) {
        out.center[index] = bounds.center[index];
        out.extents[index] = bounds.extents[index];
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.rotation[index] = bounds.rotation[index];
    }
    out.is_valid = bounds.is_valid != 0U;
    return out;
}

/** Translates the public actor descriptor snapshot into the private record. */
libuasset::WpActorDescriptorInfo
from_public_descriptor_info(const uasset_wp_actor_descriptor_info& info) noexcept {
    libuasset::WpActorDescriptorInfo out;
    out.has_default_actor_desc = info.has_default_actor_desc != 0U;
    out.is_default_actor_desc = info.is_default_actor_desc != 0U;
    out.has_base_class = info.has_base_class != 0U;
    out.base_class_is_top_level_asset_path = info.base_class_is_top_level_asset_path != 0U;
    out.has_native_class = info.has_native_class != 0U;
    out.native_class_is_top_level_asset_path = info.native_class_is_top_level_asset_path != 0U;
    out.has_guid = info.has_guid != 0U;
    out.has_discarded_guid = info.has_discarded_guid != 0U;
    out.base_class = from_public_asset_path(info.base_class);
    out.native_class = from_public_asset_path(info.native_class);
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.guid_words[index] = info.guid_words[index];
        out.discarded_guid_words[index] = info.discarded_guid_words[index];
        out.parent_actor_words[index] = info.parent_actor_words[index];
        out.folder_guid_words[index] = info.folder_guid_words[index];
        out.content_bundle_guid_words[index] = info.content_bundle_guid_words[index];
    }
    out.has_transform = info.has_transform != 0U;
    out.transform_is_relative = info.transform_is_relative != 0U;
    for (std::size_t index = 0U; index < 3U; ++index) {
        out.transform.translation[index] = info.transform.translation[index];
        out.transform.scale[index] = info.transform.scale[index];
        out.bounds_runtime_location[index] = info.bounds_runtime_location[index];
        out.bounds_runtime_extent[index] = info.bounds_runtime_extent[index];
        out.bounds_editor_min[index] = info.bounds_editor_min[index];
        out.bounds_editor_max[index] = info.bounds_editor_max[index];
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.transform.rotation[index] = info.transform.rotation[index];
    }
    out.has_spatially_loaded = info.has_spatially_loaded != 0U;
    out.spatially_loaded_is_enum = info.spatially_loaded_is_enum != 0U;
    out.spatially_loaded = info.spatially_loaded != 0U;
    out.spatially_loaded_enum_raw = info.spatially_loaded_enum_raw;
    out.has_actor_is_editor_only = info.has_actor_is_editor_only != 0U;
    out.actor_is_editor_only = info.actor_is_editor_only != 0U;
    out.has_actor_is_runtime_only = info.has_actor_is_runtime_only != 0U;
    out.actor_is_runtime_only = info.actor_is_runtime_only != 0U;
    out.has_discarded_level_bounds_relevant = info.has_discarded_level_bounds_relevant != 0U;
    out.discarded_level_bounds_relevant = info.discarded_level_bounds_relevant != 0U;
    out.has_uses_data_layer_asset = info.has_uses_data_layer_asset != 0U;
    out.uses_data_layer_asset = info.uses_data_layer_asset != 0U;
    out.has_hlod_relevant = info.has_hlod_relevant != 0U;
    out.hlod_relevant = info.hlod_relevant != 0U;
    out.has_hlod_layer = info.has_hlod_layer != 0U;
    out.hlod_layer_is_soft_path = info.hlod_layer_is_soft_path != 0U;
    out.has_actor_package = info.has_actor_package != 0U;
    out.has_actor_path = info.has_actor_path != 0U;
    out.actor_path_is_soft_path = info.actor_path_is_soft_path != 0U;
    out.has_actor_label = info.has_actor_label != 0U;
    out.has_folder_path = info.has_folder_path != 0U;
    out.has_parent_actor = info.has_parent_actor != 0U;
    out.has_absolute_flags = info.has_absolute_flags != 0U;
    out.absolute_location = info.absolute_location != 0U;
    out.absolute_rotation = info.absolute_rotation != 0U;
    out.absolute_scale = info.absolute_scale != 0U;
    out.has_folder_guid = info.has_folder_guid != 0U;
    out.has_content_bundle_guid = info.has_content_bundle_guid != 0U;
    out.content_bundle_guid_derived = info.content_bundle_guid_derived != 0U;
    out.has_main_world_only = info.has_main_world_only != 0U;
    out.main_world_only = info.main_world_only != 0U;
    out.has_listed_in_scene_outliner = info.has_listed_in_scene_outliner != 0U;
    out.listed_in_scene_outliner = info.listed_in_scene_outliner != 0U;
    out.has_external_data_layer_asset = info.has_external_data_layer_asset != 0U;
    out.has_runtime_grid = info.has_runtime_grid != 0U;
    out.bounds_form = static_cast<libuasset::WpBoundsForm>(info.bounds_form);
    out.runtime_grid = from_public_name(info.runtime_grid);
    out.has_editor_bounds_valid_flag = info.has_editor_bounds_valid_flag != 0U;
    out.editor_bounds_valid = info.editor_bounds_valid != 0U;
    out.bounds_runtime_relative = from_public_relative_bounds(info.bounds_runtime_relative);
    out.bounds_editor_relative = from_public_relative_bounds(info.bounds_editor_relative);
    out.actor_package = from_public_name(info.actor_package);
    out.actor_path_name = from_public_name(info.actor_path_name);
    out.actor_path_soft = from_public_soft_path(info.actor_path_soft);
    out.actor_label = from_public_name(info.actor_label);
    out.hlod_layer_name = from_public_name(info.hlod_layer_name);
    out.hlod_layer_soft = from_public_soft_path(info.hlod_layer_soft);
    out.folder_path = from_public_name(info.folder_path);
    out.external_data_layer_asset = from_public_soft_path(info.external_data_layer_asset);
    out.reference_count = info.reference_count;
    out.editor_only_reference_count = info.editor_only_reference_count;
    out.tag_count = info.tag_count;
    out.deprecated_layer_count = info.deprecated_layer_count;
    out.data_layer_count = info.data_layer_count;
    out.component_init_count = info.component_init_count;
    out.consumed_offset = info.consumed_offset;
    out.opaque_tail_offset = info.opaque_tail_offset;
    out.opaque_tail_size = info.opaque_tail_size;
    out.stopped_at = static_cast<libuasset::WpStopField>(info.stopped_at);
    out.has_component_payload_tail = info.has_component_payload_tail != 0U;
    return out;
}

struct ExternalReferenceCollector {
    /** Package whose tables and actor descriptors are scanned. */
    const uasset_package* package = nullptr;
    /** Unique referenced package entries in first-seen order. */
    std::vector<uasset_ofpa_external_package_missing_entry> references;
    /** Maps each ASCII-folded referenced package path to its index in references. */
    std::map<std::string, std::size_t> by_path;
    /** Total occurrences counted across all scanned reference sources. */
    std::uint32_t total_reference_count = 0U;
};

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** True when a path is empty or the literal None FName text. */
bool is_empty_or_none(const std::string& path) noexcept {
    return path.empty() || path == GNoneName;
}

/** Records one classified OFPA external actor package reference occurrence. */
uasset_status record_external_reference(ExternalReferenceCollector& collector,
                                        const std::string& path, std::uint32_t source_kind,
                                        std::uint32_t source_index, uasset_error* error) {
    if (is_empty_or_none(path))
        return UASSET_OK;
    OwnedUassetString prefix;
    OwnedUassetString base_filename;
    std::uint32_t kind = 0U;
    std::uint32_t scheme = 0U;
    std::uint8_t has_scheme = 0U;
    const uasset_status classified = uasset_ofpa_classify_package_path(
        path.c_str(), &kind, &scheme, &has_scheme, prefix.out(), base_filename.out(), error);
    if (classified == UASSET_ERROR_INVALID_ARGUMENT ||
        classified == UASSET_ERROR_MALFORMED_STRUCTURE) {
        if (error != nullptr)
            uasset_error_clear(error);
        return UASSET_OK;
    }
    if (classified != UASSET_OK)
        return classified;
    if (kind != UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS && kind != UASSET_OFPA_PACKAGE_CONTENT_BUNDLE &&
        kind != UASSET_OFPA_PACKAGE_EDL)
        return UASSET_OK;

    ++collector.total_reference_count;
    const std::string folded_path = fold_ascii(path);
    const std::map<std::string, std::size_t>::iterator found = collector.by_path.find(folded_path);
    if (found != collector.by_path.end()) {
        ++collector.references[found->second].reference_count;
        return UASSET_OK;
    }
    uasset_ofpa_external_package_missing_entry entry;
    entry.path = path;
    entry.source_kind = source_kind;
    entry.source_index = source_index;
    entry.reference_count = 1U;
    const std::size_t new_index = collector.references.size();
    collector.references.push_back(std::move(entry));
    collector.by_path.emplace(folded_path, new_index);
    return UASSET_OK;
}

/** Resolves an FName reference and records it as a candidate package path. */
uasset_status record_name_reference(ExternalReferenceCollector& collector, uasset_name_ref name,
                                    std::uint32_t source_kind, std::uint32_t source_index,
                                    uasset_error* error) {
    std::string path;
    const uasset_status status = resolve_name_text(collector.package, name, path, error);
    if (status != UASSET_OK)
        return status;
    return record_external_reference(collector, path, source_kind, source_index, error);
}

/** Resolves an FName to its package component and records it as a candidate path. */
uasset_status record_package_name_reference(ExternalReferenceCollector& collector,
                                            uasset_name_ref name, std::uint32_t source_kind,
                                            std::uint32_t source_index, uasset_error* error) {
    std::string path;
    const uasset_status status = resolve_name_text(collector.package, name, path, error);
    if (status != UASSET_OK)
        return status;
    return record_external_reference(collector, package_component_from_path(path), source_kind,
                                     source_index, error);
}

/** Extracts the package component from one package-local soft object path. */
uasset_status soft_object_path_package(const uasset_package* package, std::uint32_t index,
                                       std::string& out_package, uasset_error* error) {
    out_package.clear();
    const libuasset::Package& internal = package->package;
    if (index >= internal.soft_object_paths.entries.size())
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Soft object path index is out of range");
    const libuasset::SoftObjectPath& path = internal.soft_object_paths.entries[index];
    if (path.variant == libuasset::SoftObjectPath::Variant::modern_direct) {
        if (internal.names.is_none(path.package_name))
            return UASSET_OK;
        libuasset::ValueResult<std::string> resolved =
            libuasset::resolve_name_ref(internal, path.package_name);
        if (!resolved)
            return set_error(error, resolved.error());
        out_package = package_component_from_path(std::move(*resolved));
        return UASSET_OK;
    }
    if (path.variant == libuasset::SoftObjectPath::Variant::legacy_fname_fstring) {
        if (internal.names.is_none(path.legacy_asset_path))
            return UASSET_OK;
        libuasset::ValueResult<std::string> resolved =
            libuasset::resolve_name_ref(internal, path.legacy_asset_path);
        if (!resolved)
            return set_error(error, resolved.error());
        out_package = package_component_from_path(std::move(*resolved));
        return UASSET_OK;
    }
    out_package = package_component_from_path(path.legacy_full_path.to_utf8());
    return UASSET_OK;
}

/** Resolves the containing package name for one import package index. */
uasset_status resolve_import_containing_package(const libuasset::Package& package,
                                                std::uint32_t import_index,
                                                std::string& out_package, uasset_error* error) {
    out_package.clear();
    const std::size_t import_count = package.imports.entries().size();
    if (import_index >= import_count)
        return fail(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                    "Import index is outside import table bounds");
    const std::size_t export_count = package.exports.entries().size();
    std::set<std::int64_t> visited;
    std::int64_t current = -static_cast<std::int64_t>(import_index) - 1;
    while (current < 0) {
        const std::size_t index = static_cast<std::size_t>(-current - 1);
        if (index >= import_count)
            return fail(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                        "Import outer chain is out of range");
        if (!visited.insert(current).second)
            return fail(error, UASSET_ERROR_MALFORMED_STRUCTURE, "Import outer chain cycles");
        const libuasset::ImportEntry& entry = package.imports.entries()[index];
        if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
            libuasset::ValueResult<std::string> name =
                libuasset::resolve_name_ref(package, entry.package_name);
            if (!name)
                return set_error(error, name.error());
            out_package = std::move(*name);
            return UASSET_OK;
        }
        if (entry.outer_index == 0) {
            libuasset::ValueResult<std::string> name =
                libuasset::resolve_name_ref(package, entry.object_name);
            if (!name)
                return set_error(error, name.error());
            out_package = std::move(*name);
            return UASSET_OK;
        }
        current = entry.outer_index;
    }
    if (current > 0 && static_cast<std::uint64_t>(current) > export_count) {
        return fail(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                    "Import outer chain export link is out of range");
    }
    // An import nested under a local export has no external package dependency.
    return UASSET_OK;
}

/** Scans import table entries through their resolved containing package. */
uasset_status scan_imports(ExternalReferenceCollector& collector, uasset_error* error) {
    const libuasset::Package& internal = collector.package->package;
    const std::uint32_t count = static_cast<std::uint32_t>(internal.imports.entries().size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::string package_path;
        const uasset_status resolve_status =
            resolve_import_containing_package(internal, index, package_path, error);
        if (resolve_status != UASSET_OK)
            return resolve_status;
        const uasset_status record_status = record_external_reference(
            collector, package_path, UASSET_OFPA_EXTERNAL_REFERENCE_IMPORT_TABLE, index, error);
        if (record_status != UASSET_OK)
            return record_status;
    }
    return UASSET_OK;
}

/** Scans soft package reference declaration names. */
uasset_status scan_soft_package_references(ExternalReferenceCollector& collector,
                                           uasset_error* error) {
    uasset_package* package = const_cast<uasset_package*>(collector.package);
    const std::uint32_t count = static_cast<std::uint32_t>(
        collector.package->package.soft_package_references.references.size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_name_ref name{0U, 0U};
        uasset_status status =
            uasset_package_get_soft_package_reference(package, index, &name, error);
        if (status != UASSET_OK)
            return status;
        status = record_name_reference(
            collector, name, UASSET_OFPA_EXTERNAL_REFERENCE_SOFT_PACKAGE_REFERENCE, index, error);
        if (status != UASSET_OK)
            return status;
    }
    return UASSET_OK;
}

/** Scans package soft object path table package components. */
uasset_status scan_soft_object_paths(ExternalReferenceCollector& collector, uasset_error* error) {
    const std::uint32_t count =
        static_cast<std::uint32_t>(collector.package->package.soft_object_paths.entries.size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        std::string package_path;
        uasset_status status =
            soft_object_path_package(collector.package, index, package_path, error);
        if (status != UASSET_OK)
            return status;
        status = record_external_reference(
            collector, package_path, UASSET_OFPA_EXTERNAL_REFERENCE_SOFT_OBJECT_PATH, index, error);
        if (status != UASSET_OK)
            return status;
    }
    return UASSET_OK;
}

/** Adapts one private FName reference to the C ABI name record. */
uasset_name_ref to_public_name(libuasset::NameRef name) noexcept {
    uasset_name_ref out{};
    out.index = name.index;
    out.number = name.number;
    return out;
}

/** Records descriptor package fields for one decoded actor descriptor. */
uasset_status record_descriptor_references(ExternalReferenceCollector& collector,
                                           const libuasset::WpActorDescriptorInfo& info,
                                           std::uint32_t source_index, uasset_error* error) {
    if (info.has_actor_package) {
        const uasset_status status = record_name_reference(
            collector, to_public_name(info.actor_package),
            UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR, source_index, error);
        if (status != UASSET_OK)
            return status;
    }
    if (info.has_actor_path) {
        uasset_status status = UASSET_OK;
        if (info.actor_path_is_soft_path) {
            if (info.actor_path_soft.has_package_name) {
                status = record_name_reference(
                    collector, to_public_name(info.actor_path_soft.package_name),
                    UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR, source_index, error);
            }
        } else {
            status = record_package_name_reference(collector, to_public_name(info.actor_path_name),
                                                   UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR,
                                                   source_index, error);
        }
        if (status != UASSET_OK)
            return status;
    }
    if (info.has_hlod_layer) {
        uasset_status status = UASSET_OK;
        if (info.hlod_layer_is_soft_path) {
            if (info.hlod_layer_soft.has_package_name) {
                status = record_name_reference(
                    collector, to_public_name(info.hlod_layer_soft.package_name),
                    UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR, source_index, error);
            }
        } else {
            status = record_package_name_reference(collector, to_public_name(info.hlod_layer_name),
                                                   UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR,
                                                   source_index, error);
        }
        if (status != UASSET_OK)
            return status;
    }
    if (info.has_external_data_layer_asset && info.external_data_layer_asset.has_package_name) {
        const uasset_status status = record_name_reference(
            collector, to_public_name(info.external_data_layer_asset.package_name),
            UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR, source_index, error);
        if (status != UASSET_OK)
            return status;
    }
    return UASSET_OK;
}

/** Scans package-local actor metadata descriptors for OFPA references. */
uasset_status scan_actor_descriptors(ExternalReferenceCollector& collector,
                                     const uasset_world_partition_versions* versions,
                                     uasset_error* error) {
    ActorDescriptorScan scan;
    libuasset::WorldPartitionVersions private_versions;
    const libuasset::WorldPartitionVersions* effective = nullptr;
    if (versions != nullptr) {
        private_versions = translate_world_partition_versions(*versions);
        effective = &private_versions;
    }
    uasset_status status =
        scan_package_actor_descriptors(collector.package, effective, false, scan, error);
    if (status != UASSET_OK)
        return status;
    for (const ActorDescriptorRecord& record : scan.decoded) {
        status = record_descriptor_references(collector, record.info,
                                              record.match_info.object_index, error);
        if (status != UASSET_OK)
            return status;
    }
    return UASSET_OK;
}

/** Normalizes a probe callback failure without allocating or losing diagnostics. */
uasset_status normalize_probe_failure(uasset_error* error, uasset_status status) noexcept {
    if (error == nullptr)
        return status;
    error->struct_size = static_cast<std::uint32_t>(sizeof(uasset_error));
    error->code = status;
    error->severity = UASSET_SEVERITY_ERROR;
    if (error->category[0] == '\0')
        copy_c_string(error->category, sizeof(error->category), uasset_status_name(status));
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
uasset_status export_matches_class(uasset_package* package, std::uint32_t export_index,
                                   const char* expected_path, bool& matches, uasset_error* error) {
    matches = false;
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    uasset_status status = uasset_package_get_export(package, export_index, &entry, error);
    if (status != UASSET_OK)
        return status;
    OwnedUassetString class_path;
    status = uasset_package_resolve_reference(package, entry.class_index, class_path.out(), error);
    if (status != UASSET_OK)
        return status;
    const uasset_string& class_path_value = class_path.value();
    const char* text = class_path_value.data != nullptr ? class_path_value.data : "";
    std::uint8_t equal = 0U;
    status = uasset_object_paths_equal(text, expected_path, &equal, error);
    if (status != UASSET_OK)
        return status;
    matches = equal != 0U;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_validate_ofpa_package_metadata(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_ofpa_package_validation* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            if (versions != nullptr && versions->struct_size != 0U &&
                versions->struct_size < sizeof(uasset_world_partition_versions))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Versions struct_size is too small");

            uasset_package_info info;
            std::memset(&info, 0, sizeof(info));
            uasset_status status =
                uasset_package_get_info(const_cast<uasset_package*>(package), &info, error);
            if (status != UASSET_OK)
                return status;
            uasset_package_details details;
            std::memset(&details, 0, sizeof(details));
            status =
                uasset_package_get_details(const_cast<uasset_package*>(package), &details, error);
            if (status != UASSET_OK)
                return status;

            uasset_ofpa_package_validation result;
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
                status = export_matches_class(const_cast<uasset_package*>(package), export_index,
                                              GWorldClassPath, is_world, error);
                if (status != UASSET_OK)
                    return status;
                if (is_world)
                    ++result.world_export_count;
                bool is_world_partition = false;
                status = export_matches_class(const_cast<uasset_package*>(package), export_index,
                                              GWorldPartitionClassPath, is_world_partition, error);
                if (status != UASSET_OK)
                    return status;
                if (is_world_partition)
                    ++result.world_partition_export_count;
            }
            result.has_world_export = result.world_export_count != 0U ? 1U : 0U;
            result.has_world_partition_export = result.world_partition_export_count != 0U ? 1U : 0U;

            OwnedUassetString package_name;
            status = uasset_package_get_package_name(const_cast<uasset_package*>(package),
                                                     package_name.out(), error);
            if (status != UASSET_OK)
                return status;
            std::string package_path;
            if (package_name.value().data != nullptr)
                package_path.assign(package_name.value().data, package_name.value().length);

            OwnedUassetString prefix;
            OwnedUassetString base_filename;
            const uasset_status classify_status = uasset_ofpa_classify_package_path(
                package_path.c_str(), &result.package_path_kind, &result.package_path_scheme,
                &result.package_path_has_scheme, prefix.out(), base_filename.out(), error);
            bool package_path_malformed = false;
            if (classify_status == UASSET_OK) {
                result.package_path_is_ofpa = 1U;
            } else if (classify_status == UASSET_ERROR_INVALID_ARGUMENT) {
                /* Ordinary non-OFPA package paths are not an error. */
                result.package_path_kind = UASSET_OFPA_PACKAGE_NONE;
                result.package_path_scheme = 0U;
                result.package_path_has_scheme = 0U;
                if (error != nullptr)
                    uasset_error_clear(error);
            } else if (classify_status == UASSET_ERROR_MALFORMED_STRUCTURE) {
                package_path_malformed = true;
                result.issue_flags |= UASSET_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH;
                if (error != nullptr)
                    uasset_error_clear(error);
            } else {
                return classify_status;
            }

            OwnedUassetString class_path;
            uasset_actor_metadata* metadata = nullptr;
            std::uint8_t metadata_found = 0U;
            std::uint32_t metadata_object_index = 0U;
            status = uasset_package_find_actor_registry_metadata(
                package, &metadata_found, &metadata_object_index, class_path.out(), &metadata,
                error);
            if (status != UASSET_OK) {
                uasset_actor_metadata_release(metadata);
                return status;
            }
            if (metadata_found != 0U) {
                result.has_actor_registry_metadata = 1U;
                result.actor_registry_object_index = metadata_object_index;
                uasset_actor_registry_metadata_validation validation;
                std::memset(&validation, 0, sizeof(validation));
                status = uasset_package_validate_actor_registry_metadata(
                    package, metadata_object_index, versions, &validation, error);
                if (status != UASSET_OK) {
                    uasset_actor_metadata_release(metadata);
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
            uasset_actor_metadata_release(metadata);

            if (result.contains_map != 0U && result.world_export_count == 0U)
                result.issue_flags |= UASSET_OFPA_VALIDATION_ISSUE_MAP_FLAG_WITHOUT_WORLD_EXPORT;
            if (result.world_export_count != 0U && result.contains_map == 0U)
                result.issue_flags |= UASSET_OFPA_VALIDATION_ISSUE_WORLD_EXPORT_WITHOUT_MAP_FLAG;
            if (result.has_world_tile != 0U && result.contains_map == 0U &&
                result.contains_map_data == 0U)
                result.issue_flags |= UASSET_OFPA_VALIDATION_ISSUE_WORLD_TILE_WITHOUT_MAP_FLAG;
            if (result.world_partition_export_count != 0U && result.contains_map == 0U)
                result.issue_flags |= UASSET_OFPA_VALIDATION_ISSUE_WORLD_PARTITION_WITHOUT_MAP_FLAG;
            if (result.has_actor_registry_metadata != 0U && result.package_path_is_ofpa == 0U &&
                !package_path_malformed)
                result.issue_flags |=
                    UASSET_OFPA_VALIDATION_ISSUE_ACTOR_REGISTRY_NOT_ON_OFPA_PACKAGE;
            const bool ofpa_actor_kind =
                result.package_path_is_ofpa != 0U &&
                result.package_path_kind != UASSET_OFPA_PACKAGE_EXTERNAL_OBJECTS;
            if (ofpa_actor_kind && result.has_actor_registry_metadata == 0U)
                result.issue_flags |=
                    UASSET_OFPA_VALIDATION_ISSUE_OFPA_PACKAGE_WITHOUT_ACTOR_REGISTRY;
            if (result.actor_registry_consistency_checked != 0U &&
                result.actor_registry_has_class_fields != 0U &&
                result.actor_registry_class_matches_base == 0U &&
                result.actor_registry_class_matches_native == 0U)
                result.issue_flags |= UASSET_OFPA_VALIDATION_ISSUE_ACTOR_CLASS_PATH_MISMATCH;

            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA package metadata validation failure");
}

uasset_status uasset_package_validate_ofpa_external_packages(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_ofpa_external_package_exists_fn exists, void* user_data,
    uasset_ofpa_external_package_report** out_report, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || exists == nullptr || out_report == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, existence probe and report output are required");
            if (versions != nullptr && versions->struct_size != 0U &&
                versions->struct_size < sizeof(uasset_world_partition_versions))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Versions struct_size is too small");

            ExternalReferenceCollector collector;
            collector.package = package;
            uasset_status status = scan_imports(collector, error);
            if (status != UASSET_OK)
                return status;
            status = scan_soft_package_references(collector, error);
            if (status != UASSET_OK)
                return status;
            status = scan_soft_object_paths(collector, error);
            if (status != UASSET_OK)
                return status;
            status = scan_actor_descriptors(collector, versions, error);
            if (status != UASSET_OK)
                return status;

            std::unique_ptr<uasset_ofpa_external_package_report> report =
                std::make_unique<uasset_ofpa_external_package_report>();
            report->info.struct_size = sizeof(report->info);
            report->info.total_reference_count = collector.total_reference_count;
            report->info.unique_package_count =
                static_cast<std::uint32_t>(collector.references.size());
            for (const uasset_ofpa_external_package_missing_entry& reference :
                 collector.references) {
                std::uint8_t exists_value = 0U;
                status = exists(user_data, reference.path.c_str(), &exists_value, error);
                if (status != UASSET_OK)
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
            return UASSET_OK;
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
 * @return UASSET_OK or a validation error status.
 */
uasset_status collect_ofpa_descriptor_references(const uasset_package* package,
                                                 const uasset_wp_actor_descriptor_info* info,
                                                 uasset_ofpa_external_package_report** out_report,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || info == nullptr || out_report == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, descriptor info and report output are required");
            ExternalReferenceCollector collector;
            collector.package = package;
            const uasset_status status = record_descriptor_references(
                collector, from_public_descriptor_info(*info), 0U, error);
            if (status != UASSET_OK)
                return status;
            std::unique_ptr<uasset_ofpa_external_package_report> report =
                std::make_unique<uasset_ofpa_external_package_report>();
            report->info.struct_size = sizeof(report->info);
            report->info.total_reference_count = collector.total_reference_count;
            report->info.unique_package_count =
                static_cast<std::uint32_t>(collector.references.size());
            report->info.missing_package_count = report->info.unique_package_count;
            report->missing = std::move(collector.references);
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA descriptor reference collection failure");
}

} // namespace libuasset::c_api_detail

uasset_status
uasset_ofpa_external_package_report_get_info(const uasset_ofpa_external_package_report* report,
                                             uasset_ofpa_external_package_validation_info* out_info,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Report and info output are required");
            *out_info = report->info;
            out_info->struct_size = sizeof(*out_info);
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA external package report info read failure");
}

uint32_t uasset_ofpa_external_package_report_missing_count(
    const uasset_ofpa_external_package_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->missing.size());
}

uasset_status uasset_ofpa_external_package_report_get_missing(
    const uasset_ofpa_external_package_report* report, uint32_t index,
    uasset_ofpa_external_package_missing_info* out_info, uasset_string* out_package_path,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr || out_package_path == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Report, missing entry output and path output are required");
            if (output_ranges_overlap(out_info, sizeof(*out_info), out_package_path,
                                      sizeof(*out_package_path)))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing entry info and path outputs must not overlap");
            if (index >= report->missing.size())
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing external package index is out of range");
            const uasset_ofpa_external_package_missing_entry& entry = report->missing[index];
            OwnedUassetString path;
            const uasset_status status = make_uasset_string(entry.path, path.out(), error);
            if (status != UASSET_OK)
                return status;
            uasset_ofpa_external_package_missing_info info;
            std::memset(&info, 0, sizeof(info));
            info.struct_size = sizeof(info);
            info.source_kind = entry.source_kind;
            info.source_index = entry.source_index;
            info.reference_count = entry.reference_count;
            *out_info = info;
            *out_package_path = path.release();
            return UASSET_OK;
        },
        GSection, "Unexpected OFPA external package missing entry read failure");
}

void uasset_ofpa_external_package_report_release(uasset_ofpa_external_package_report* report) {
    delete report;
}
