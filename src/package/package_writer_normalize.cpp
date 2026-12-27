// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer.h"

#include <cstdint>

#include "core/versioning.h"
#include "package/package_summary.h"
#include "package/package_writer_layout.h"

namespace libuasset {

namespace {

/** Initial generation count assigned to programmatic packages. */
constexpr std::int32_t kInitialGenerationCount = 1;

/** Sentinel marking an absent optional offset or count. */
constexpr std::int32_t kAbsentOffset = -1;

} // namespace

bool normalize_programmatic_package(const Package& package, PackageSummary& summary,
                                    Diagnostics& diagnostics) {
    const PackageFileVersion& versions = summary.versions;
    if (summary.compression_flags != 0U || !summary.compressed_chunks.empty()) {
        return false;
    }
    summary.name_count = static_cast<std::int32_t>(package.names.entries().size());
    summary.import_count = static_cast<std::int32_t>(package.imports.entries().size());
    summary.export_count = static_cast<std::int32_t>(package.exports.entries().size());
    summary.soft_object_paths_count =
        static_cast<std::int32_t>(package.soft_object_paths.entries.size());
    summary.gatherable_text_data_count =
        static_cast<std::int32_t>(package.gatherable_text.entries.size());
    summary.soft_package_references_count =
        static_cast<std::int32_t>(package.soft_package_references.references.size());
    summary.import_type_hierarchies_count =
        static_cast<std::int32_t>(package.import_type_hierarchies.entries.size());
    summary.generation_count = kInitialGenerationCount;
    summary.generations = {
        GenerationInfo{summary.export_count, summary.name_count},
    };
    summary.has_saved_hash = versions.ue5 >= ue5_version::kPackageSavedHash;
    summary.has_legacy_guid = !summary.has_saved_hash;
    summary.has_persistent_guid = versions.ue4 >= ue4_version::kPackageOwner;
    summary.has_owner_persistent_guid = versions.ue4 >= ue4_version::kPackageOwner &&
                                        versions.ue4 < ue4_version::kNonOuterPackageImport;
    summary.localization_id = FString::empty();
    summary.package_name = FString::empty();
    summary.additional_packages_to_cook.clear();
    summary.chunk_ids.clear();
    summary.has_legacy_chunk_id = false;
    summary.legacy_chunk_id = 0;
    summary.compression_flags = 0;
    summary.compressed_chunks.clear();
    summary.data_resource_offset = kAbsentOffset;
    summary.preload_dependency_count = kAbsentOffset;
    summary.payload_toc_offset = kAbsentOffset;
    summary.names_referenced_from_export_data_count =
        versions.ue5_at_least(ue5_version::kNamesReferencedFromExportData) ? summary.name_count : 0;
    if (!summary.has_saved_by_engine_version) {
        summary.has_saved_by_engine_version = true;
        summary.saved_by_engine_version = EngineVersion{};
    }
    if (!summary.has_compatible_with_engine_version) {
        summary.has_compatible_with_engine_version = true;
        summary.compatible_with_engine_version = summary.saved_by_engine_version;
    }
    (void)diagnostics;
    return true;
}

} // namespace libuasset
