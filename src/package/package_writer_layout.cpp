// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer.h"

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/blake3.h"
#include "core/versioning.h"
#include "format/package_format_constants.h"
#include "package/package_sections.h"
#include "package/package_summary.h"
#include "package/package_tables.h"

#include "package/package_writer_layout.h"
#include "package/package_writer_offset_table.h"

namespace libuasset {

namespace {

/** Storage word value with every bit set. */
constexpr std::uint32_t kBitArrayAllOnes = 0xFFFFFFFFU;

/** Fixed header size of one serialized thumbnail payload. */
constexpr std::uint64_t kThumbnailPayloadHeaderSize = 12U;

} // namespace

Status build_names_blob(const Package& package, bool swapped, std::vector<std::uint8_t>& out) {
    BinaryWriter writer(swapped);
    const Status status = package.names.write(writer, package.summary.versions);
    if (!status) {
        return status;
    }
    out = writer.take_bytes();
    return {};
}

Status build_section_blobs(const Package& package, bool swapped, HeaderBlobs& blobs) {
    const PackageFileVersion& versions = package.summary.versions;
    const CustomVersionContainer& custom = package.summary.custom_versions;
    const VersionView view(versions, custom);

    Status status = build_names_blob(package, swapped, blobs.names);
    if (!status) {
        return status;
    }

    blobs.has_soft_paths_field = versions.ue5_at_least(ue5_version::kAddSoftObjectPathList);
    if (blobs.has_soft_paths_field) {
        BinaryWriter writer(swapped);
        status = package.soft_object_paths.write(writer, view);
        if (!status) {
            return status;
        }
        blobs.soft_paths = writer.take_bytes();
    }

    blobs.has_gatherable_field = versions.ue4_at_least(ue4_version::kSerializeTextInPackages);
    if (blobs.has_gatherable_field) {
        BinaryWriter writer(swapped);
        status =
            package.gatherable_text.write(writer, view, package.summary.is_filter_editor_only());
        if (!status) {
            return status;
        }
        blobs.gatherable = writer.take_bytes();
    }

    blobs.has_metadata_field = versions.ue5_at_least(ue5_version::kMetadataSerializationOffset) &&
                               (package.metadata.present || package.programmatic);
    blobs.metadata_section = package.metadata;
    if (blobs.has_metadata_field) {
        BinaryWriter writer(swapped);
        status = blobs.metadata_section.write(writer, view, package.soft_object_paths);
        if (!status) {
            return status;
        }
        blobs.metadata = writer.take_bytes();
    }

    {
        BinaryWriter writer(swapped);
        status = package.imports.write(writer, versions);
        if (!status) {
            return status;
        }
        blobs.imports = writer.take_bytes();
    }

    {
        BinaryWriter writer(swapped);
        status = package.exports.write(writer, versions);
        if (!status) {
            return status;
        }
        blobs.exports_placeholder = writer.take_bytes();
    }

    blobs.depends_present = package.depends_map.present;
    if (blobs.depends_present) {
        BinaryWriter writer(swapped);
        status = package.depends_map.write(writer);
        if (!status) {
            return status;
        }
        blobs.depends = writer.take_bytes();
    }

    blobs.has_soft_refs_field = versions.ue4_at_least(ue4_version::kSoftPackageReferences) &&
                                package.soft_package_references.present;
    if (blobs.has_soft_refs_field) {
        BinaryWriter writer(swapped);
        status = package.soft_package_references.write(writer);
        if (!status) {
            return status;
        }
        blobs.soft_refs = writer.take_bytes();
    }

    blobs.has_searchable_field = versions.ue4_at_least(ue4_version::kSearchableNames) &&
                                 (package.searchable_names.present ||
                                  (package.programmatic && package.searchable_names.present));
    if (blobs.has_searchable_field) {
        BinaryWriter writer(swapped);
        status = package.searchable_names.write(writer);
        if (!status) {
            return status;
        }
        blobs.searchable = writer.take_bytes();
    }

    blobs.has_ith_field = versions.ue5_at_least(ue5_version::kImportTypeHierarchies) &&
                          package.import_type_hierarchies.present;
    if (blobs.has_ith_field) {
        BinaryWriter writer(swapped);
        status = package.import_type_hierarchies.write(writer);
        if (!status) {
            return status;
        }
        blobs.ith = writer.take_bytes();
    }

    blobs.thumbnails = package.thumbnails;
    blobs.has_thumbnail = blobs.thumbnails.present;
    if (blobs.has_thumbnail) {
        BinaryWriter writer(swapped);
        status = blobs.thumbnails.write(writer, 0);
        if (!status) {
            return status;
        }
        blobs.thumbnail_placeholder = writer.take_bytes();
    }

    blobs.registry = package.asset_registry;
    if (package.programmatic) {
        blobs.registry.present = true;
        blobs.registry.has_dependency_offset_field =
            versions.ue4_at_least(ue4_version::kAssetRegistryDependencyFlags);
        blobs.registry.dependency.present = blobs.registry.has_dependency_offset_field;
        const std::int32_t import_count =
            static_cast<std::int32_t>(package.imports.entries().size());
        const std::int32_t soft_count =
            static_cast<std::int32_t>(package.soft_package_references.references.size());
        blobs.registry.dependency.import_used_in_game = BitArray{};
        blobs.registry.dependency.import_used_in_game.num_bits = import_count;
        const std::size_t import_words =
            (static_cast<std::size_t>(import_count) + kBitArrayWordMask) / kBitArrayWordBits;
        blobs.registry.dependency.import_used_in_game.words.assign(import_words, kBitArrayAllOnes);
        if (!blobs.registry.dependency.import_used_in_game.words.empty() &&
            (static_cast<std::uint32_t>(import_count) & kBitArrayWordMask) != 0U) {
            blobs.registry.dependency.import_used_in_game.words.back() =
                (1U << (static_cast<std::uint32_t>(import_count) & kBitArrayWordMask)) - 1U;
        }
        blobs.registry.dependency.soft_package_used_in_game = BitArray{};
        blobs.registry.dependency.soft_package_used_in_game.num_bits = soft_count;
        const std::size_t soft_words =
            (static_cast<std::size_t>(soft_count) + kBitArrayWordMask) / kBitArrayWordBits;
        blobs.registry.dependency.soft_package_used_in_game.words.assign(soft_words,
                                                                         kBitArrayAllOnes);
        if (!blobs.registry.dependency.soft_package_used_in_game.words.empty() &&
            (static_cast<std::uint32_t>(soft_count) & kBitArrayWordMask) != 0U) {
            blobs.registry.dependency.soft_package_used_in_game.words.back() =
                (1U << (static_cast<std::uint32_t>(soft_count) & kBitArrayWordMask)) - 1U;
        }
        blobs.registry.dependency.extra_package_dependencies.clear();
    }
    blobs.has_registry = blobs.registry.present;
    if (blobs.has_registry) {
        BinaryWriter writer(swapped);
        status = blobs.registry.write(writer, versions, 0);
        if (!status) {
            return status;
        }
        blobs.registry_placeholder = writer.take_bytes();
    }

    blobs.has_world_tile = package.world_tile_info.present;
    if (blobs.has_world_tile) {
        const bool has_loaded_bytes =
            package.loaded_from_source && package.world_tile_range.present;
        std::vector<std::uint8_t> serialized;
        Status write_status =
            std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                       "World tile info writer is unavailable", "world-tile-info"));
        if (versions.ue4_at_least(ue4_version::kWorldLevelInfo)) {
            BinaryWriter writer(swapped);
            write_status = package.world_tile_info.write(writer, versions, package.limits);
            if (write_status) {
                serialized = writer.take_bytes();
            }
        } else if (!has_loaded_bytes || package.world_tile_modified) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "World tile info writer requires the UE4 world-level info gate",
                           "world-tile-info", 0U, "world_tile_info",
                           "FileVersionUE4>=" + std::to_string(ue4_version::kWorldLevelInfo)));
        }
        if (has_loaded_bytes) {
            const SectionRange& range = package.world_tile_range;
            if (range.offset > package.original_bytes.size() ||
                range.end > package.original_bytes.size() || range.end < range.offset) {
                return std::unexpected(make_error(ErrorCategory::preservation,
                                                  "World tile info source range is invalid"));
            }
            std::vector<std::uint8_t> retained;
            if (range.size() > package.original_bytes.size() - range.offset) {
                return std::unexpected(make_error(ErrorCategory::preservation,
                                                  "World tile info source range is invalid"));
            }
            retained.assign(package.original_bytes.begin() +
                                static_cast<std::ptrdiff_t>(range.offset),
                            package.original_bytes.begin() +
                                static_cast<std::ptrdiff_t>(range.offset + range.size()));
            if (write_status) {
                const bool changed = package.world_tile_modified || serialized != retained;
                blobs.world_tile = changed ? std::move(serialized) : std::move(retained);
            } else if (package.world_tile_modified) {
                return std::unexpected(write_status.error());
            } else {
                blobs.world_tile = std::move(retained);
            }
        } else {
            if (!write_status) {
                return std::unexpected(write_status.error());
            }
            blobs.world_tile = std::move(serialized);
        }
    }

    if (package.summary.preload_dependency_count > 0) {
        if (package.preload_dependencies.size() !=
            static_cast<std::size_t>(package.summary.preload_dependency_count)) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "PreloadDependencyCount does not match parsed preload dependency array"));
        }
        BinaryWriter writer(swapped);
        for (std::int32_t dependency : package.preload_dependencies) {
            writer.write_i32(dependency);
        }
        blobs.preload = writer.take_bytes();
        blobs.has_preload_blob = true;
    }
    return {};
}

Status compute_canonical_layout(const HeaderBlobs& blobs, const Package& package,
                                std::uint64_t header_prefix_size, HeaderOffsets& offsets) {
    const PackageFileVersion& versions = package.summary.versions;
    std::uint64_t cursor = header_prefix_size;
    offsets.offset_table_offset = 0;
    offsets.offset_table_size = 0;
    if (package.offset_table.present) {
        const ValueResult<OffsetTableRebuildPlan> table =
            plan_offset_table_rebuild(package, blobs, false, header_prefix_size);
        if (!table) {
            return std::unexpected(table.error());
        }
        offsets.offset_table_offset = table->table_offset;
        offsets.offset_table_size = table->table_size;
        cursor = table->table_offset + table->table_size;
    }
    offsets.name_offset = cursor;
    cursor += blobs.names.size();
    if (blobs.has_soft_paths_field) {
        offsets.soft_path_offset = cursor;
        cursor += blobs.soft_paths.size();
    }
    if (blobs.has_gatherable_field) {
        offsets.gatherable_offset = cursor;
        cursor += blobs.gatherable.size();
    }
    if (blobs.has_metadata_field) {
        offsets.metadata_offset = cursor;
        cursor += blobs.metadata.size();
    } else {
        offsets.metadata_offset = 0;
    }
    offsets.import_offset = cursor;
    cursor += blobs.imports.size();
    offsets.export_offset = cursor;
    cursor += blobs.exports_placeholder.size();
    if (versions.ue5_at_least(ue5_version::kVerseCells)) {
        offsets.cell_export_offset = cursor;
        offsets.cell_import_offset = cursor;
    } else {
        offsets.cell_export_offset = 0;
        offsets.cell_import_offset = 0;
    }
    if (blobs.depends_present) {
        offsets.depends_offset = cursor;
        cursor += blobs.depends.size();
    } else {
        offsets.depends_offset = 0;
    }
    if (blobs.has_soft_refs_field) {
        offsets.soft_ref_offset = cursor;
        cursor += blobs.soft_refs.size();
    } else {
        offsets.soft_ref_offset = 0;
    }
    if (blobs.has_searchable_field) {
        offsets.searchable_offset = cursor;
        cursor += blobs.searchable.size();
    } else {
        offsets.searchable_offset = 0;
    }
    if (blobs.has_ith_field) {
        offsets.ith_offset = cursor;
        cursor += blobs.ith.size();
    } else {
        offsets.ith_offset = 0;
    }
    if (blobs.has_thumbnail) {
        offsets.thumbnail_offset = cursor;
        cursor += blobs.thumbnail_placeholder.size();
    } else {
        offsets.thumbnail_offset = 0;
    }
    if (blobs.has_registry) {
        offsets.registry_offset = cursor;
        cursor += blobs.registry_placeholder.size();
    } else {
        offsets.registry_offset = 0;
    }
    if (blobs.has_world_tile) {
        offsets.world_tile_offset = cursor;
        cursor += blobs.world_tile.size();
    } else {
        offsets.world_tile_offset = 0;
    }
    offsets.preload_offset = cursor;
    cursor += blobs.preload.size();
    offsets.total_header_size = cursor;
    return {};
}

Status compute_original_layout(const Package& package, const HeaderBlobs& blobs,
                               std::uint64_t summary_length, HeaderOffsets& offsets) {
    const PackageSummary& summary = package.summary;
    if (summary_length != summary.summary_end_offset) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Summary length changed; original header layout cannot "
                                          "be preserved"));
    }
    if (summary.legacy_unpacked.offset_table_offset != 0 && !package.offset_table.present) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Offset table state is inconsistent"));
    }
    const std::uint64_t header_size = static_cast<std::uint64_t>(summary.total_header_size);
    if (header_size > package.original_bytes.size() || header_size < summary.summary_end_offset) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Original header size is invalid"));
    }
    offsets.offset_table_offset = 0;
    offsets.offset_table_size = 0;
    if (package.offset_table.present) {
        if (package.offset_table.offset !=
                static_cast<std::uint64_t>(summary.legacy_unpacked.offset_table_offset) ||
            package.offset_table.end_offset < package.offset_table.offset ||
            package.offset_table.end_offset > header_size) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Original offset table range is inconsistent"));
        }
        offsets.offset_table_offset = package.offset_table.offset;
        offsets.offset_table_size = package.offset_table.end_offset - package.offset_table.offset;
    }
    const VersionView view(summary.versions, summary.custom_versions);

    if (blobs.names.size() != package.name_range.size()) {
        return std::unexpected(make_error(ErrorCategory::preservation, "Name table size changed"));
    }
    offsets.name_offset = static_cast<std::uint64_t>(summary.name_offset);

    if (blobs.has_soft_paths_field) {
        if (blobs.soft_paths.size() != package.soft_path_range.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Soft object path table size changed"));
        }
        offsets.soft_path_offset = static_cast<std::uint64_t>(summary.soft_object_paths_offset);
    }
    if (blobs.has_gatherable_field) {
        if (blobs.gatherable.size() != package.gatherable_range.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Gatherable text section size changed"));
        }
        offsets.gatherable_offset = static_cast<std::uint64_t>(summary.gatherable_text_data_offset);
    }
    if (blobs.has_metadata_field) {
        if (blobs.metadata.size() != package.metadata_range.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Metadata section size changed"));
        }
        offsets.metadata_offset = static_cast<std::uint64_t>(summary.metadata_offset);
    } else if (!blobs.metadata.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Metadata section presence changed"));
    } else {
        offsets.metadata_offset = static_cast<std::uint64_t>(summary.metadata_offset);
    }
    if (blobs.imports.size() != package.import_range.size()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Import table size changed"));
    }
    offsets.import_offset = static_cast<std::uint64_t>(summary.import_offset);
    if (blobs.exports_placeholder.size() != package.export_range.size()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Export table size changed"));
    }
    offsets.export_offset = static_cast<std::uint64_t>(summary.export_offset);
    if (view.ue5_at_least(ue5_version::kVerseCells)) {
        offsets.cell_export_offset = static_cast<std::uint64_t>(summary.cell_export_offset);
        offsets.cell_import_offset = static_cast<std::uint64_t>(summary.cell_import_offset);
    }
    if (blobs.depends_present) {
        if (!package.depends_range.present ||
            blobs.depends.size() != package.depends_range.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "DependsMap size changed"));
        }
        offsets.depends_offset = static_cast<std::uint64_t>(summary.depends_offset);
    } else if (!blobs.depends.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "DependsMap presence changed"));
    } else {
        offsets.depends_offset = static_cast<std::uint64_t>(summary.depends_offset);
    }
    if (blobs.has_soft_refs_field) {
        if (blobs.soft_refs.size() != package.soft_ref_range.size()) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Soft package reference list size changed"));
        }
        offsets.soft_ref_offset =
            static_cast<std::uint64_t>(summary.soft_package_references_offset);
    } else if (!blobs.soft_refs.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Soft package reference presence changed"));
    } else {
        offsets.soft_ref_offset =
            static_cast<std::uint64_t>(summary.soft_package_references_offset);
    }
    if (blobs.has_searchable_field) {
        if (blobs.searchable.size() != package.searchable_range.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Searchable names section size changed"));
        }
        offsets.searchable_offset = static_cast<std::uint64_t>(summary.searchable_names_offset);
    } else if (!blobs.searchable.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Searchable names presence changed"));
    } else {
        offsets.searchable_offset = static_cast<std::uint64_t>(summary.searchable_names_offset);
    }
    if (blobs.has_ith_field) {
        if (blobs.ith.size() != package.ith_range.size()) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Import type hierarchy section size changed"));
        }
        offsets.ith_offset = static_cast<std::uint64_t>(summary.import_type_hierarchies_offset);
    } else if (!blobs.ith.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Import type hierarchy presence changed"));
    } else {
        offsets.ith_offset = static_cast<std::uint64_t>(summary.import_type_hierarchies_offset);
    }
    std::uint64_t thumbnail_table_end = 0;
    std::uint64_t thumbnail_payload_end = 0;
    if (blobs.has_thumbnail) {
        if (!package.thumbnail_table_range.present) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Thumbnail section presence changed"));
        }
        std::uint64_t payload_total = 0;
        for (const ThumbnailTableEntry& entry : blobs.thumbnails.entries) {
            const std::uint64_t payload_size =
                kThumbnailPayloadHeaderSize +
                static_cast<std::uint64_t>(entry.thumbnail.compressed_data.size());
            if (payload_total > std::numeric_limits<std::uint64_t>::max() - payload_size) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation, "Thumbnail payload sizes overflow"));
            }
            payload_total += payload_size;
        }
        if (payload_total > blobs.thumbnail_placeholder.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Thumbnail section blob is inconsistent"));
        }
        const std::uint64_t table_size = blobs.thumbnail_placeholder.size() - payload_total;
        if (package.thumbnail_table_range.offset !=
                static_cast<std::uint64_t>(summary.thumbnail_table_offset) ||
            package.thumbnail_table_range.size() != table_size) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Thumbnail table layout changed"));
        }
        if (payload_total > package.thumbnail_table_range.offset) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Thumbnail payload region precedes header start"));
        }
        offsets.thumbnail_offset = package.thumbnail_table_range.offset - payload_total;
        if (table_size > header_size - package.thumbnail_table_range.offset ||
            package.thumbnail_table_range.offset > header_size) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Thumbnail table extends beyond TotalHeaderSize"));
        }
        thumbnail_table_end = offsets.thumbnail_offset + table_size;
        if (package.thumbnail_payload_ranges.size() != blobs.thumbnails.entries.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Thumbnail payload range count changed"));
        }
        for (std::size_t index = 0; index < blobs.thumbnails.entries.size(); ++index) {
            const ThumbnailTableEntry& entry = blobs.thumbnails.entries[index];
            const SectionRange& range = package.thumbnail_payload_ranges[index];
            const std::uint64_t expected_size =
                kThumbnailPayloadHeaderSize +
                static_cast<std::uint64_t>(entry.thumbnail.compressed_data.size());
            if (!range.present || range.end < range.offset ||
                range.offset != entry.original_payload_offset ||
                range.size() != entry.original_payload_size || range.size() != expected_size ||
                range.end > header_size) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation, "Thumbnail payload layout changed"));
            }
            if (range.end > thumbnail_payload_end) {
                thumbnail_payload_end = range.end;
            }
        }
    } else {
        offsets.thumbnail_offset = static_cast<std::uint64_t>(summary.thumbnail_table_offset);
    }
    if (blobs.has_registry) {
        if (!package.registry_main_range.present ||
            blobs.registry_placeholder.size() !=
                (package.registry_dep_range.present
                     ? package.registry_main_range.size() + package.registry_dep_range.size()
                     : package.registry_main_range.size())) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Asset registry section size changed"));
        }
        if (package.registry_dep_range.present &&
            package.registry_dep_range.offset != package.registry_main_range.end) {
            return std::unexpected(make_error(
                ErrorCategory::preservation,
                "Asset registry dependency record is not contiguous with its main record"));
        }
        offsets.registry_offset = static_cast<std::uint64_t>(summary.asset_registry_data_offset);
    } else if (!blobs.registry_placeholder.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Asset registry presence changed"));
    } else {
        offsets.registry_offset = static_cast<std::uint64_t>(summary.asset_registry_data_offset);
    }
    if (blobs.has_world_tile) {
        if (blobs.world_tile.size() != package.world_tile_range.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "World tile info section size changed"));
        }
        offsets.world_tile_offset = static_cast<std::uint64_t>(summary.world_tile_info_data_offset);
    } else {
        offsets.world_tile_offset = static_cast<std::uint64_t>(summary.world_tile_info_data_offset);
    }
    if (blobs.preload.size() != package.preload_range.size()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Preload dependency array size changed"));
    }
    offsets.preload_offset = static_cast<std::uint64_t>(summary.preload_dependency_offset);
    offsets.total_header_size = header_size;
    // Counts below 1, including -1 and 0, mean no preload bytes exist and the
    // stored offset is ignored. Do not treat that raw value as a live span.
    const std::uint64_t preload_end =
        blobs.has_preload_blob ? offsets.preload_offset + blobs.preload.size() : 0U;

    // Sanity check that all non-empty section extents lie inside the header.
    const std::uint64_t max_end =
        std::max({offsets.name_offset + blobs.names.size(),
                  offsets.soft_path_offset + blobs.soft_paths.size(),
                  offsets.gatherable_offset + blobs.gatherable.size(),
                  offsets.metadata_offset + blobs.metadata.size(),
                  offsets.import_offset + blobs.imports.size(),
                  offsets.export_offset + blobs.exports_placeholder.size(),
                  offsets.depends_offset + blobs.depends.size(),
                  offsets.soft_ref_offset + blobs.soft_refs.size(),
                  offsets.searchable_offset + blobs.searchable.size(),
                  offsets.ith_offset + blobs.ith.size(), thumbnail_table_end, thumbnail_payload_end,
                  offsets.registry_offset + blobs.registry_placeholder.size(),
                  offsets.world_tile_offset + blobs.world_tile.size(), preload_end});
    if (max_end > offsets.total_header_size) {
        return std::unexpected(make_error(
            ErrorCategory::preservation, "Original header section extends beyond TotalHeaderSize"));
    }
    return {};
}

Status check_unknown_header_bytes(const Package& package, std::uint64_t old_header_size) {
    struct Interval {
        std::uint64_t start;
        std::uint64_t end;
    };
    std::vector<Interval> intervals;
    auto add_range = [&](const SectionRange& range) {
        if (range.present && range.end > range.offset) {
            intervals.push_back(Interval{range.offset, range.end});
        }
    };
    add_range(package.summary_range);
    add_range(package.name_range);
    add_range(package.soft_path_range);
    add_range(package.gatherable_range);
    add_range(package.metadata_range);
    add_range(package.import_range);
    add_range(package.export_range);
    add_range(package.depends_range);
    add_range(package.soft_ref_range);
    add_range(package.searchable_range);
    add_range(package.ith_range);
    add_range(package.thumbnail_table_range);
    for (const SectionRange& range : package.thumbnail_payload_ranges) {
        add_range(range);
    }
    add_range(package.registry_main_range);
    add_range(package.registry_dep_range);
    add_range(package.world_tile_range);
    add_range(package.preload_range);
    if (package.offset_table.present) {
        for (const OffsetTableRange& table_range : package.offset_table.table_ranges) {
            if (table_range.end > table_range.offset) {
                intervals.push_back(Interval{table_range.offset, table_range.end});
            }
        }
        if (package.offset_table.end_offset > package.offset_table.offset) {
            intervals.push_back(
                Interval{package.offset_table.offset, package.offset_table.end_offset});
        }
    }
    std::sort(intervals.begin(), intervals.end(), [](const Interval& left, const Interval& right) {
        if (left.start != right.start) {
            return left.start < right.start;
        }
        return left.end < right.end;
    });
    std::uint64_t cursor = 0;
    for (const Interval& interval : intervals) {
        const std::uint64_t start = std::min(interval.start, old_header_size);
        const std::uint64_t end = std::min(interval.end, old_header_size);
        if (start > cursor) {
            for (std::uint64_t offset = cursor; offset < start; ++offset) {
                if (offset < package.original_bytes.size() &&
                    package.original_bytes[static_cast<std::size_t>(offset)] != 0U) {
                    return std::unexpected(
                        make_error(ErrorCategory::preservation,
                                   "Uninterpreted nonzero bytes exist in header gap [" +
                                       std::to_string(cursor) + ", " + std::to_string(start) +
                                       "); refusing to drop them while relocating header sections",
                                   "package-writer", offset));
                }
            }
        }
        if (end > cursor) {
            cursor = end;
        }
    }
    if (cursor < old_header_size) {
        for (std::uint64_t offset = cursor; offset < old_header_size; ++offset) {
            if (offset < package.original_bytes.size() &&
                package.original_bytes[static_cast<std::size_t>(offset)] != 0U) {
                return std::unexpected(make_error(
                    ErrorCategory::preservation,
                    "Uninterpreted nonzero bytes exist in header tail gap; refusing to drop them",
                    "package-writer", offset));
            }
        }
    }
    return {};
}

Status check_unknown_tail_gaps(const Package& package, std::uint64_t old_header_size,
                               std::uint64_t old_export_end, std::uint64_t old_end_tag_offset) {
    if (old_header_size >= old_export_end || package.original_export_offsets.empty()) {
        return {};
    }
    struct Interval {
        std::uint64_t start;
        std::uint64_t end;
    };
    std::vector<Interval> intervals;
    for (std::size_t index = 0; index < package.original_export_offsets.size(); ++index) {
        const std::int64_t offset = package.original_export_offsets[index];
        const std::int64_t size = package.original_export_sizes[index];
        if (offset < 0 || size <= 0) {
            continue;
        }
        const std::uint64_t start = static_cast<std::uint64_t>(offset);
        const std::uint64_t end = start + static_cast<std::uint64_t>(size);
        intervals.push_back(
            Interval{std::max(start, old_header_size), std::min(end, old_end_tag_offset)});
    }
    std::sort(intervals.begin(), intervals.end(), [](const Interval& left, const Interval& right) {
        if (left.start != right.start) {
            return left.start < right.start;
        }
        return left.end < right.end;
    });
    std::uint64_t cursor = old_header_size;
    for (const Interval& interval : intervals) {
        if (interval.start > cursor) {
            for (std::uint64_t offset = cursor; offset < interval.start; ++offset) {
                if (offset < package.original_bytes.size() &&
                    package.original_bytes[static_cast<std::size_t>(offset)] != 0U) {
                    return std::unexpected(make_error(
                        ErrorCategory::preservation,
                        "Uninterpreted nonzero bytes exist between export payloads; cannot "
                        "relocate export region safely",
                        "package-writer", offset));
                }
            }
        }
        if (interval.end > cursor) {
            cursor = interval.end;
        }
    }
    if (cursor < old_export_end) {
        for (std::uint64_t offset = cursor; offset < old_export_end; ++offset) {
            if (offset < package.original_bytes.size() &&
                package.original_bytes[static_cast<std::size_t>(offset)] != 0U) {
                return std::unexpected(make_error(
                    ErrorCategory::preservation,
                    "Uninterpreted nonzero bytes exist after export payloads; cannot relocate "
                    "export region safely",
                    "package-writer", offset));
            }
        }
    }
    return {};
}

Status get_payload_span(const Package& package, std::size_t export_index,
                        std::span<const std::uint8_t>& out) {
    if (export_index > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "Export index exceeds uint32"));
    }
    if (!package.get_export_payload(static_cast<std::uint32_t>(export_index), out)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Unable to access payload bytes for export " +
                                              std::to_string(export_index)));
    }
    return {};
}

} // namespace libuasset
