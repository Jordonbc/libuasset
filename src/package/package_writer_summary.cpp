// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

#include "core/versioning.h"
#include "package/package_writer_layout.h"

namespace libuasset {

namespace {

/** Fixed header size of one serialized thumbnail payload. */
constexpr std::uint64_t kThumbnailPayloadHeaderSize = 12U;

/** Serialized byte length of every thumbnail payload plus its header. */
std::uint64_t thumbnail_payloads_size(const ThumbnailSection& section) {
    std::uint64_t total = 0;
    for (const ThumbnailTableEntry& entry : section.entries) {
        const std::uint64_t size =
            kThumbnailPayloadHeaderSize +
            static_cast<std::uint64_t>(entry.thumbnail.compressed_data.size());
        if (total > std::numeric_limits<std::uint64_t>::max() - size) {
            return std::numeric_limits<std::uint64_t>::max();
        }
        total += size;
    }
    return total;
}

} // namespace

Status apply_final_layout_summary(const Package& package, const HeaderBlobs& blobs,
                                  const HeaderOffsets& offsets, const ExportTable& final_exports,
                                  bool using_original_layout, std::int64_t bulk_data_start_offset,
                                  std::int64_t payload_toc_offset, PackageSummary& summary) {
    summary.name_count = static_cast<std::int32_t>(package.names.entries().size());
    summary.name_offset = static_cast<std::int32_t>(offsets.name_offset);
    if (summary.versions.ue5_at_least(ue5_version::kNamesReferencedFromExportData)) {
        // Explicit replacement payloads may reference arbitrary header-only
        // FNames; their opaque bytes cannot be enumerated generically. Edited
        // writes therefore use the compatible NameCount upper bound when any
        // payload override or extra export/name exists, or when an export object
        // name lies above the stored boundary. Untouched rewrites stay identical.
        bool needs_raise = summary.names_referenced_from_export_data_count < 0 ||
                           summary.names_referenced_from_export_data_count > summary.name_count;
        const bool names_changed = package.loaded_name_count != package.names.entries().size();
        const bool exports_changed =
            final_exports.entries().size() != package.original_export_offsets.size();
        bool payload_overridden = false;
        for (const std::optional<std::vector<std::uint8_t>>& override :
             package.export_payload_overrides) {
            if (override.has_value()) {
                payload_overridden = true;
                break;
            }
        }
        if (!needs_raise && package.modified &&
            (payload_overridden || names_changed || exports_changed)) {
            for (const ExportEntry& entry : final_exports.entries()) {
                if (entry.object_name.index >= summary.names_referenced_from_export_data_count) {
                    needs_raise = true;
                    break;
                }
            }
        }
        if (needs_raise) {
            summary.names_referenced_from_export_data_count = summary.name_count;
        }
    }
    if (blobs.has_soft_paths_field) {
        summary.soft_object_paths_count =
            static_cast<std::int32_t>(package.soft_object_paths.entries.size());
        summary.soft_object_paths_offset = static_cast<std::int32_t>(offsets.soft_path_offset);
    }
    if (blobs.has_gatherable_field) {
        summary.gatherable_text_data_count =
            static_cast<std::int32_t>(package.gatherable_text.entries.size());
        summary.gatherable_text_data_offset = static_cast<std::int32_t>(offsets.gatherable_offset);
    }
    if (blobs.has_metadata_field) {
        summary.metadata_offset = static_cast<std::int32_t>(offsets.metadata_offset);
    } else {
        summary.metadata_offset =
            package.loaded_from_source ? static_cast<std::int32_t>(offsets.metadata_offset) : 0;
    }
    summary.import_count = static_cast<std::int32_t>(package.imports.entries().size());
    summary.import_offset = static_cast<std::int32_t>(offsets.import_offset);
    summary.export_count = static_cast<std::int32_t>(final_exports.entries().size());
    summary.export_offset = static_cast<std::int32_t>(offsets.export_offset);
    if (summary.versions.ue5_at_least(ue5_version::kVerseCells)) {
        summary.cell_export_count = 0;
        summary.cell_import_count = 0;
        summary.cell_export_offset = static_cast<std::int32_t>(offsets.cell_export_offset);
        summary.cell_import_offset = static_cast<std::int32_t>(offsets.cell_import_offset);
    }
    summary.depends_offset = static_cast<std::int32_t>(offsets.depends_offset);
    if (summary.versions.ue4_at_least(ue4_version::kSoftPackageReferences)) {
        summary.soft_package_references_count =
            static_cast<std::int32_t>(package.soft_package_references.references.size());
        summary.soft_package_references_offset = static_cast<std::int32_t>(offsets.soft_ref_offset);
    }
    if (summary.versions.ue4_at_least(ue4_version::kSearchableNames)) {
        summary.searchable_names_offset = static_cast<std::int32_t>(offsets.searchable_offset);
    }
    if (blobs.has_thumbnail) {
        if (using_original_layout) {
            summary.thumbnail_table_offset = package.summary.thumbnail_table_offset;
        } else {
            const std::uint64_t payload_bytes = thumbnail_payloads_size(blobs.thumbnails);
            if (offsets.thumbnail_offset >
                    static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) ||
                payload_bytes >
                    static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) -
                        offsets.thumbnail_offset) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Thumbnail table offset exceeds int32"));
            }
            summary.thumbnail_table_offset =
                static_cast<std::int32_t>(offsets.thumbnail_offset + payload_bytes);
        }
    } else {
        summary.thumbnail_table_offset = static_cast<std::int32_t>(offsets.thumbnail_offset);
    }
    if (summary.versions.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        summary.import_type_hierarchies_count =
            static_cast<std::int32_t>(package.import_type_hierarchies.entries.size());
        summary.import_type_hierarchies_offset = static_cast<std::int32_t>(offsets.ith_offset);
    }
    summary.asset_registry_data_offset = static_cast<std::int32_t>(offsets.registry_offset);
    summary.bulk_data_start_offset = bulk_data_start_offset;
    if (summary.versions.ue4_at_least(ue4_version::kWorldLevelInfo)) {
        summary.world_tile_info_data_offset = static_cast<std::int32_t>(offsets.world_tile_offset);
    }
    if (summary.versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
        if (!using_original_layout || summary.preload_dependency_count > 0) {
            summary.preload_dependency_offset = static_cast<std::int32_t>(offsets.preload_offset);
        } else {
            summary.preload_dependency_offset = package.summary.preload_dependency_offset;
        }
    }
    if (package.offset_table.present) {
        summary.legacy_unpacked.offset_table_offset =
            static_cast<std::int64_t>(offsets.offset_table_offset);
        summary.legacy_unpacked.had_packed_offset = offsets.offset_table_offset != 0U;
    }
    summary.total_header_size = static_cast<std::int32_t>(offsets.total_header_size);
    if (summary.versions.ue5_at_least(ue5_version::kPayloadToc)) {
        summary.payload_toc_offset = payload_toc_offset;
    }
    return {};
}

} // namespace libuasset
