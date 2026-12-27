// SPDX-License-Identifier: MPL-2.0

#include "package/package_summary.h"

#include <limits>
#include <span>

namespace libuasset {

namespace {

/** Legacy file version value whose summary omits the UE3 version field. */
constexpr std::int32_t kLegacyVersionWithoutUE3Field = -4;
/** Legacy file version at or below which the UE5 version field is present. */
constexpr std::int32_t kFirstLegacyVersionWithUE5Field = -8;
/** Legacy file version above which texture allocations are serialized. */
constexpr std::int32_t kLegacyVersionWithTextureAllocations = -7;
/** Count written for the unsupported legacy compressed-chunk array. */
constexpr std::int32_t kNoCompressedChunks = 0;

} // namespace

Status write_package_summary(BinaryWriter& writer, const PackageSummary& summary,
                             std::uint64_t* saved_hash_offset) {
    writer.write_u32(kPackageFileTag);

    ValueResult<std::int32_t> raw_legacy = pack_legacy_file_version(
        summary.versions.legacy_file_version, summary.legacy_unpacked.offset_table_offset);
    if (!raw_legacy) {
        return std::unexpected(raw_legacy.error());
    }
    writer.write_i32(*raw_legacy);

    if (summary.versions.legacy_file_version != kLegacyVersionWithoutUE3Field) {
        writer.write_i32(summary.versions.legacy_ue3_version);
    }
    writer.write_i32(summary.versions.ue4);
    if (summary.versions.legacy_file_version <= kFirstLegacyVersionWithUE5Field) {
        writer.write_i32(summary.versions.ue5);
    }
    writer.write_i32(summary.versions.licensee);

    const bool saved_hash_gate = summary.versions.ue5 >= ue5_version::kPackageSavedHash;
    if (saved_hash_gate) {
        if (saved_hash_offset != nullptr) {
            *saved_hash_offset = writer.size();
        }
        writer.write_bytes(
            std::span<const std::uint8_t>(summary.saved_hash.data(), summary.saved_hash.size()));
        writer.write_i32(summary.total_header_size);
    }

    const Status custom_status =
        summary.custom_versions.write(writer, summary.versions.legacy_file_version);
    if (!custom_status) {
        return custom_status;
    }

    if (!saved_hash_gate) {
        writer.write_i32(summary.total_header_size);
    }

    const VersionView versions(summary.versions, summary.custom_versions);
    Status status = writer.write_fstring(summary.package_name);
    if (!status) {
        return status;
    }
    writer.write_u32(summary.effective_package_flags());

    writer.write_i32(summary.name_count);
    writer.write_i32(summary.name_offset);
    if (versions.ue5_at_least(ue5_version::kAddSoftObjectPathList)) {
        writer.write_i32(summary.soft_object_paths_count);
        writer.write_i32(summary.soft_object_paths_offset);
    }
    if (!summary.is_filter_editor_only() && versions.ue4_at_least(ue4_version::kLocalizationId)) {
        status = writer.write_fstring(summary.localization_id);
        if (!status) {
            return status;
        }
    }
    if (versions.ue4_at_least(ue4_version::kSerializeTextInPackages)) {
        writer.write_i32(summary.gatherable_text_data_count);
        writer.write_i32(summary.gatherable_text_data_offset);
    }
    writer.write_i32(summary.export_count);
    writer.write_i32(summary.export_offset);
    writer.write_i32(summary.import_count);
    writer.write_i32(summary.import_offset);
    if (versions.ue5_at_least(ue5_version::kVerseCells)) {
        writer.write_i32(summary.cell_export_count);
        writer.write_i32(summary.cell_export_offset);
        writer.write_i32(summary.cell_import_count);
        writer.write_i32(summary.cell_import_offset);
    }
    if (versions.ue5_at_least(ue5_version::kMetadataSerializationOffset)) {
        writer.write_i32(summary.metadata_offset);
    }
    writer.write_i32(summary.depends_offset);
    if (versions.ue4_at_least(ue4_version::kSoftPackageReferences)) {
        writer.write_i32(summary.soft_package_references_count);
        writer.write_i32(summary.soft_package_references_offset);
    }
    if (versions.ue4_at_least(ue4_version::kSearchableNames)) {
        writer.write_i32(summary.searchable_names_offset);
    }
    writer.write_i32(summary.thumbnail_table_offset);
    if (versions.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        writer.write_i32(summary.import_type_hierarchies_count);
        writer.write_i32(summary.import_type_hierarchies_offset);
    }
    if (!saved_hash_gate) {
        writer.write_guid(summary.legacy_guid);
    }
    if (!summary.is_filter_editor_only() && versions.ue4_at_least(ue4_version::kPackageOwner)) {
        writer.write_guid(summary.persistent_guid);
        if (versions.ue4() < ue4_version::kNonOuterPackageImport) {
            writer.write_guid(summary.owner_persistent_guid);
        }
    }

    if (summary.generations.size() >
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Too many generation records"));
    }
    writer.write_i32(static_cast<std::int32_t>(summary.generations.size()));
    for (const GenerationInfo& generation : summary.generations) {
        writer.write_i32(generation.export_count);
        writer.write_i32(generation.name_count);
    }

    if (versions.ue4_at_least(ue4_version::kEngineVersionObject)) {
        const EngineVersion& saved_version = summary.has_raw_saved_by_engine_version
                                                 ? summary.raw_saved_by_engine_version
                                                 : summary.saved_by_engine_version;
        writer.write_engine_version(saved_version);
        if (versions.ue4_at_least(ue4_version::kCompatibleEngineVersion)) {
            const EngineVersion& compatible_version =
                summary.has_raw_compatible_with_engine_version
                    ? summary.raw_compatible_with_engine_version
                    : summary.compatible_with_engine_version;
            writer.write_engine_version(compatible_version);
        }
    } else {
        writer.write_i32(summary.engine_changelist);
    }

    writer.write_u32(summary.compression_flags);
    // Compressed legacy chunks are unsupported for serialization; write an empty array.
    writer.write_i32(kNoCompressedChunks);
    writer.write_u32(summary.package_source);

    if (summary.additional_packages_to_cook.size() >
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Too many AdditionalPackagesToCook entries"));
    }
    writer.write_i32(static_cast<std::int32_t>(summary.additional_packages_to_cook.size()));
    for (const FString& entry : summary.additional_packages_to_cook) {
        status = writer.write_fstring(entry);
        if (!status) {
            return status;
        }
    }

    if (summary.versions.legacy_file_version > kLegacyVersionWithTextureAllocations) {
        writer.write_i32(summary.num_texture_allocations);
    }

    writer.write_i32(summary.asset_registry_data_offset);
    writer.write_i64(summary.bulk_data_start_offset);
    if (versions.ue4_at_least(ue4_version::kWorldLevelInfo)) {
        writer.write_i32(summary.world_tile_info_data_offset);
    }
    if (versions.ue4_at_least(ue4_version::kChunkIdsArray)) {
        if (summary.chunk_ids.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Too many ChunkIDs"));
        }
        writer.write_i32(static_cast<std::int32_t>(summary.chunk_ids.size()));
        for (std::int32_t chunk_id : summary.chunk_ids) {
            writer.write_i32(chunk_id);
        }
    } else if (versions.ue4_at_least(ue4_version::kAddedChunkId)) {
        writer.write_i32(summary.has_legacy_chunk_id ? summary.legacy_chunk_id : 0);
    }

    if (versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
        writer.write_i32(summary.preload_dependency_count);
        writer.write_i32(summary.preload_dependency_offset);
    }
    if (versions.ue5_at_least(ue5_version::kNamesReferencedFromExportData)) {
        writer.write_i32(summary.names_referenced_from_export_data_count);
    }
    if (versions.ue5_at_least(ue5_version::kPayloadToc)) {
        writer.write_i64(summary.payload_toc_offset);
    }
    if (versions.ue5_at_least(ue5_version::kDataResources)) {
        writer.write_i32(summary.data_resource_offset);
    }
    return {};
}

} // namespace libuasset
