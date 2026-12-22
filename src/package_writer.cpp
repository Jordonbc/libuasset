#include "package_writer.h"

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "blake3.h"
#include "package_sections.h"
#include "package_summary.h"
#include "package_tables.h"
#include "versioning.h"

namespace libuasset {

namespace {

struct HeaderBlobs {
    std::vector<std::uint8_t> names;
    std::vector<std::uint8_t> soft_paths;
    std::vector<std::uint8_t> gatherable;
    std::vector<std::uint8_t> metadata;
    std::vector<std::uint8_t> imports;
    std::vector<std::uint8_t> exports_placeholder;
    std::vector<std::uint8_t> depends;
    std::vector<std::uint8_t> soft_refs;
    std::vector<std::uint8_t> searchable;
    std::vector<std::uint8_t> ith;
    std::vector<std::uint8_t> world_tile;
    std::vector<std::uint8_t> preload;
    std::vector<std::uint8_t> registry_placeholder;
    std::vector<std::uint8_t> thumbnail_placeholder;
    AssetRegistrySection registry;
    ThumbnailSection thumbnails;
    MetadataSection metadata_section;
    bool has_soft_paths_field = false;
    bool has_gatherable_field = false;
    bool has_metadata_field = false;
    bool has_soft_refs_field = false;
    bool has_searchable_field = false;
    bool has_ith_field = false;
    bool has_thumbnail = false;
    bool has_registry = false;
    bool has_world_tile = false;
    bool has_preload_blob = false;
    bool depends_present = false;
};

struct HeaderOffsets {
    std::uint64_t name_offset = 0;
    std::uint64_t soft_path_offset = 0;
    std::uint64_t gatherable_offset = 0;
    std::uint64_t metadata_offset = 0;
    std::uint64_t import_offset = 0;
    std::uint64_t export_offset = 0;
    std::uint64_t cell_export_offset = 0;
    std::uint64_t cell_import_offset = 0;
    std::uint64_t depends_offset = 0;
    std::uint64_t soft_ref_offset = 0;
    std::uint64_t searchable_offset = 0;
    std::uint64_t ith_offset = 0;
    std::uint64_t thumbnail_offset = 0;
    std::uint64_t registry_offset = 0;
    std::uint64_t world_tile_offset = 0;
    std::uint64_t preload_offset = 0;
    std::uint64_t total_header_size = 0;
};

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
        status = package.gatherable_text.write(writer, view);
        if (!status) {
            return status;
        }
        blobs.gatherable = writer.take_bytes();
    }

    blobs.has_metadata_field =
        versions.ue5_at_least(ue5_version::kMetadataSerializationOffset) &&
        (package.metadata.present || package.programmatic);
    blobs.metadata_section = package.metadata;
    if (blobs.has_metadata_field) {
        BinaryWriter writer(swapped);
        status = blobs.metadata_section.write(writer, view);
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
            (static_cast<std::size_t>(import_count) + 31U) / 32U;
        blobs.registry.dependency.import_used_in_game.words.assign(import_words, 0xFFFFFFFFU);
        if (!blobs.registry.dependency.import_used_in_game.words.empty() &&
            (import_count & 31) != 0) {
            blobs.registry.dependency.import_used_in_game.words.back() =
                (1U << (import_count & 31)) - 1U;
        }
        blobs.registry.dependency.soft_package_used_in_game = BitArray{};
        blobs.registry.dependency.soft_package_used_in_game.num_bits = soft_count;
        const std::size_t soft_words =
            (static_cast<std::size_t>(soft_count) + 31U) / 32U;
        blobs.registry.dependency.soft_package_used_in_game.words.assign(soft_words, 0xFFFFFFFFU);
        if (!blobs.registry.dependency.soft_package_used_in_game.words.empty() &&
            (soft_count & 31) != 0) {
            blobs.registry.dependency.soft_package_used_in_game.words.back() =
                (1U << (soft_count & 31)) - 1U;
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
        if (!package.loaded_from_source || !package.world_tile_range.present) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "World tile info serialization is preservation-only; a loaded source range is "
                "required"));
        }
        const SectionRange& range = package.world_tile_range;
        if (range.offset > package.original_bytes.size() ||
            range.end > package.original_bytes.size() || range.end < range.offset) {
            return std::unexpected(make_error(
                ErrorCategory::preservation, "World tile info source range is invalid"));
        }
        blobs.world_tile.assign(
            package.original_bytes.begin() + static_cast<std::ptrdiff_t>(range.offset),
            package.original_bytes.begin() + static_cast<std::ptrdiff_t>(range.end));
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
                                std::uint64_t summary_length, HeaderOffsets& offsets) {
    const PackageFileVersion& versions = package.summary.versions;
    std::uint64_t cursor = summary_length;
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
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Offset table state is inconsistent"));
    }
    const std::uint64_t header_size = static_cast<std::uint64_t>(summary.total_header_size);
    if (header_size > package.original_bytes.size() || header_size < summary.summary_end_offset) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Original header size is invalid"));
    }
    const VersionView view(summary.versions, summary.custom_versions);

    if (blobs.names.size() != package.name_range.size()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Name table size changed"));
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
        offsets.gatherable_offset =
            static_cast<std::uint64_t>(summary.gatherable_text_data_offset);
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
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Soft package reference list size changed"));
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
            return std::unexpected(make_error(
                ErrorCategory::preservation, "Import type hierarchy section size changed"));
        }
        offsets.ith_offset =
            static_cast<std::uint64_t>(summary.import_type_hierarchies_offset);
    } else if (!blobs.ith.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Import type hierarchy presence changed"));
    } else {
        offsets.ith_offset =
            static_cast<std::uint64_t>(summary.import_type_hierarchies_offset);
    }
    if (blobs.has_thumbnail) {
        if (!package.thumbnail_table_range.present) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Thumbnail section presence changed"));
        }
        offsets.thumbnail_offset = static_cast<std::uint64_t>(summary.thumbnail_table_offset);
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
        offsets.world_tile_offset =
            static_cast<std::uint64_t>(summary.world_tile_info_data_offset);
    } else {
        offsets.world_tile_offset =
            static_cast<std::uint64_t>(summary.world_tile_info_data_offset);
    }
    if (blobs.preload.size() != package.preload_range.size()) {
        return std::unexpected(
            make_error(ErrorCategory::preservation, "Preload dependency array size changed"));
    }
    offsets.preload_offset = static_cast<std::uint64_t>(summary.preload_dependency_offset);
    offsets.total_header_size = header_size;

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
                  offsets.ith_offset + blobs.ith.size(),
                  offsets.thumbnail_offset + blobs.thumbnail_placeholder.size(),
                  offsets.registry_offset + blobs.registry_placeholder.size(),
                  offsets.world_tile_offset + blobs.world_tile.size(),
                  offsets.preload_offset + blobs.preload.size()});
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
        return std::unexpected(make_error(
            ErrorCategory::preservation,
            "Package has an offset table; relocating header/tail sections is not supported without "
            "offset-table regeneration"));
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
                    return std::unexpected(make_error(
                        ErrorCategory::preservation,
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
        intervals.push_back(Interval{std::max(start, old_header_size),
                                     std::min(end, old_end_tag_offset)});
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
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "Unable to access payload bytes for export " + std::to_string(export_index)));
    }
    return {};
}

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
    summary.generation_count = 1;
    summary.generations = {
        GenerationInfo{summary.export_count, summary.name_count},
    };
    summary.has_saved_hash = versions.ue5 >= ue5_version::kPackageSavedHash;
    summary.has_legacy_guid = !summary.has_saved_hash;
    summary.has_persistent_guid = versions.ue4 >= ue4_version::kPackageOwner;
    summary.has_owner_persistent_guid =
        versions.ue4 >= ue4_version::kPackageOwner &&
        versions.ue4 < ue4_version::kNonOuterPackageImport;
    summary.localization_id = FString::empty();
    summary.package_name = FString::empty();
    summary.additional_packages_to_cook.clear();
    summary.chunk_ids.clear();
    summary.has_legacy_chunk_id = false;
    summary.legacy_chunk_id = 0;
    summary.compression_flags = 0;
    summary.compressed_chunks.clear();
    summary.data_resource_offset = -1;
    summary.preload_dependency_count = -1;
    summary.payload_toc_offset = -1;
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

} // namespace

ValueResult<std::vector<std::uint8_t>> serialize_original_buffer(const Package& package) {
    if (!package.loaded_from_source) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Package was not loaded from an original buffer"));
    }
    return package.original_bytes;
}

ValueResult<WriteResult> serialize_package(const Package& package, const WriteOptions& options) {
    const bool source = package.loaded_from_source;
    const bool swapped = package.byte_swapped;
    PackageSummary summary = package.summary;
    Diagnostics diagnostics = package.diagnostics;

    if ((summary.package_flags & package_flags::kUnversionedProperties) != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_unversioned,
            "Cannot serialize package with PKG_UnversionedProperties set"));
    }
    if ((summary.package_flags & package_flags::kForbiddenMask) != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_cooked,
            "Cannot serialize package with cooked/filtered package flags set"));
    }
    if (summary.versions.is_unversioned_native()) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_unversioned,
                       "Cannot serialize package with zero global versions"));
    }
    if (!source) {
        if (!normalize_programmatic_package(package, summary, diagnostics)) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_compression,
                "Cannot serialize programmatic package with compressed chunks/flags"));
        }
    }
    if (summary.compression_flags != 0U || !summary.compressed_chunks.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_compression,
            "Cannot serialize package with legacy compression fields set"));
    }
    summary.data_resource_offset = -1;
    summary.compression_flags = 0;
    summary.compressed_chunks.clear();

    HeaderBlobs blobs;
    Status status = build_section_blobs(package, swapped, blobs);
    if (!status) {
        return std::unexpected(status.error());
    }

    // Determine summary length using current summary fields (offsets do not
    // affect field lengths).
    std::uint64_t summary_length = 0;
    {
        BinaryWriter summary_writer(swapped);
        status = write_package_summary(summary_writer, summary);
        if (!status) {
            return std::unexpected(status.error());
        }
        summary_length = summary_writer.size();
    }

    HeaderOffsets offsets;
    bool using_original_layout = false;
    if (source) {
        const Status original_status =
            compute_original_layout(package, blobs, summary_length, offsets);
        if (original_status) {
            using_original_layout = true;
        } else if (original_status.error().category != ErrorCategory::preservation) {
            return std::unexpected(original_status.error());
        }
    }
    if (!using_original_layout) {
        if (source) {
            status = check_unknown_header_bytes(
                package, static_cast<std::uint64_t>(package.summary.total_header_size));
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        status = compute_canonical_layout(blobs, package, summary_length, offsets);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (offsets.total_header_size >
        static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "TotalHeaderSize exceeds int32 maximum"));
    }

    // Prepare export table entries and tail layout.
    ExportTable final_exports = package.exports;
    std::vector<std::span<const std::uint8_t>> payloads(final_exports.entries().size());
    for (std::size_t index = 0; index < payloads.size(); ++index) {
        status = get_payload_span(package, index, payloads[index]);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    const std::uint64_t new_header_size = offsets.total_header_size;
    bool preserve_tail_positions = false;
    bool can_preserve_tail = source && payloads.size() == package.original_export_offsets.size() &&
                             new_header_size ==
                                 static_cast<std::uint64_t>(package.summary.total_header_size);
    if (can_preserve_tail) {
        for (std::size_t index = 0; index < payloads.size(); ++index) {
            if (package.original_export_sizes[index] < 0 ||
                static_cast<std::uint64_t>(package.original_export_sizes[index]) !=
                    payloads[index].size()) {
                can_preserve_tail = false;
                break;
            }
        }
    }
    preserve_tail_positions = can_preserve_tail;

    std::vector<std::uint8_t> pre_bulk_gap;
    std::vector<std::uint8_t> bulk_region;
    std::uint64_t new_bulk_start = 0;
    std::uint64_t new_end_tag_offset = 0;
    std::int64_t new_payload_toc_offset = summary.payload_toc_offset;

    if (preserve_tail_positions) {
        for (std::size_t index = 0; index < final_exports.entries().size(); ++index) {
            final_exports.entries()[index].serial_offset = package.original_export_offsets[index];
            final_exports.entries()[index].serial_size = package.original_export_sizes[index];
            if (payloads[index].size() !=
                static_cast<std::size_t>(package.original_export_sizes[index])) {
                return std::unexpected(
                    make_error(ErrorCategory::internal_error, "Export payload size mismatch"));
            }
        }
        new_bulk_start = summary.bulk_data_start_offset >= 0
                             ? static_cast<std::uint64_t>(summary.bulk_data_start_offset)
                             : 0;
        new_end_tag_offset = package.end_tag_offset;
        if (package.has_trailer) {
            new_payload_toc_offset = package.summary.payload_toc_offset;
        } else {
            new_payload_toc_offset =
                package.summary.payload_toc_offset <= 0 ? package.summary.payload_toc_offset : -1;
        }
    } else {
        std::uint64_t cursor = new_header_size;
        for (std::size_t index = 0; index < final_exports.entries().size(); ++index) {
            const std::uint64_t new_offset = cursor;
            const std::uint64_t size = payloads[index].size();
            const bool overridden =
                index < package.export_payload_overrides.size() &&
                package.export_payload_overrides[index].has_value();
            if (source && !overridden && index < package.original_export_offsets.size()) {
                const std::int64_t old_offset = package.original_export_offsets[index];
                const std::int64_t old_size = package.original_export_sizes[index];
                if (old_offset < 0 ||
                    static_cast<std::uint64_t>(old_offset) != new_offset) {
                    if (!options.allow_opaque_export_relocation &&
                        (old_size != 0 || size != 0)) {
                        return std::unexpected(make_error(
                            ErrorCategory::preservation,
                            "Relocating unmodified opaque export " + std::to_string(index) +
                                " from offset " + std::to_string(old_offset) + " to " +
                                std::to_string(new_offset) +
                                " is unsafe without decoding its payload; replacing the export "
                                "payload explicitly or preserving header layout is required",
                            "package-writer", new_offset));
                    }
                }
            }
            if (cursor > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) ||
                size > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) -
                           cursor) {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument, "Export offsets exceed int64"));
            }
            final_exports.entries()[index].serial_offset = static_cast<std::int64_t>(cursor);
            final_exports.entries()[index].serial_size = static_cast<std::int64_t>(size);
            cursor += size;
        }
        const std::uint64_t exports_end = cursor;
        if (source) {
            const std::uint64_t old_header_size =
                static_cast<std::uint64_t>(package.summary.total_header_size);
            const std::uint64_t old_end_tag = package.end_tag_offset;
            const std::uint64_t old_bulk_start = package.summary.bulk_data_start_offset >= 0
                                                     ? static_cast<std::uint64_t>(
                                                           package.summary.bulk_data_start_offset)
                                                     : 0;
            std::uint64_t old_export_end = old_header_size;
            for (std::size_t index = 0; index < package.original_export_offsets.size(); ++index) {
                const std::int64_t offset = package.original_export_offsets[index];
                const std::int64_t size = package.original_export_sizes[index];
                if (offset < 0 || size < 0) {
                    return std::unexpected(make_error(ErrorCategory::preservation,
                                                      "Original export range is invalid"));
                }
                const std::uint64_t end = static_cast<std::uint64_t>(offset) +
                                          static_cast<std::uint64_t>(size);
                if (end > old_export_end) {
                    old_export_end = end;
                }
            }
            if (old_export_end > old_end_tag || old_end_tag > package.original_bytes.size()) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation, "Original tail layout is invalid"));
            }
            std::uint64_t gap_start = old_export_end;
            std::uint64_t gap_end = old_export_end;
            std::uint64_t bulk_begin = old_export_end;
            if (old_bulk_start != 0) {
                if (old_bulk_start < old_export_end || old_bulk_start > old_end_tag) {
                    return std::unexpected(make_error(
                        ErrorCategory::preservation,
                        "Original BulkDataStartOffset is inconsistent with export bounds"));
                }
                gap_end = old_bulk_start;
                bulk_begin = old_bulk_start;
            }
            status = check_unknown_tail_gaps(package, old_header_size, old_export_end, old_end_tag);
            if (!status) {
                return std::unexpected(status.error());
            }
            pre_bulk_gap.assign(
                package.original_bytes.begin() + static_cast<std::ptrdiff_t>(gap_start),
                package.original_bytes.begin() + static_cast<std::ptrdiff_t>(gap_end));
            bulk_region.assign(
                package.original_bytes.begin() + static_cast<std::ptrdiff_t>(bulk_begin),
                package.original_bytes.begin() + static_cast<std::ptrdiff_t>(old_end_tag));
        }
        new_bulk_start = exports_end + pre_bulk_gap.size();
        new_end_tag_offset = new_bulk_start + bulk_region.size();
        if (package.has_trailer) {
            new_payload_toc_offset = static_cast<std::int64_t>(new_end_tag_offset + 4U);
        } else {
            new_payload_toc_offset =
                summary.payload_toc_offset <= 0 ? summary.payload_toc_offset : -1;
        }
    }

    // Populate summary with final layout values.
    summary.name_count = static_cast<std::int32_t>(package.names.entries().size());
    summary.name_offset = static_cast<std::int32_t>(offsets.name_offset);
    if (blobs.has_soft_paths_field) {
        summary.soft_object_paths_count =
            static_cast<std::int32_t>(package.soft_object_paths.entries.size());
        summary.soft_object_paths_offset = static_cast<std::int32_t>(offsets.soft_path_offset);
    }
    if (blobs.has_gatherable_field) {
        summary.gatherable_text_data_count =
            static_cast<std::int32_t>(package.gatherable_text.entries.size());
        summary.gatherable_text_data_offset =
            static_cast<std::int32_t>(offsets.gatherable_offset);
    }
    if (blobs.has_metadata_field) {
        summary.metadata_offset = static_cast<std::int32_t>(offsets.metadata_offset);
    } else {
        summary.metadata_offset =
            source ? static_cast<std::int32_t>(offsets.metadata_offset) : 0;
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
        summary.soft_package_references_offset =
            static_cast<std::int32_t>(offsets.soft_ref_offset);
    }
    if (summary.versions.ue4_at_least(ue4_version::kSearchableNames)) {
        summary.searchable_names_offset = static_cast<std::int32_t>(offsets.searchable_offset);
    }
    summary.thumbnail_table_offset = static_cast<std::int32_t>(offsets.thumbnail_offset);
    if (summary.versions.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        summary.import_type_hierarchies_count =
            static_cast<std::int32_t>(package.import_type_hierarchies.entries.size());
        summary.import_type_hierarchies_offset =
            static_cast<std::int32_t>(offsets.ith_offset);
    }
    summary.asset_registry_data_offset = static_cast<std::int32_t>(offsets.registry_offset);
    summary.bulk_data_start_offset = static_cast<std::int64_t>(new_bulk_start);
    if (summary.versions.ue4_at_least(ue4_version::kWorldLevelInfo)) {
        summary.world_tile_info_data_offset =
            static_cast<std::int32_t>(offsets.world_tile_offset);
    }
    if (summary.versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
        summary.preload_dependency_offset = static_cast<std::int32_t>(offsets.preload_offset);
    }
    summary.total_header_size = static_cast<std::int32_t>(offsets.total_header_size);
    if (summary.versions.ue5_at_least(ue5_version::kPayloadToc)) {
        summary.payload_toc_offset = new_payload_toc_offset;
    }
    if (summary.versions.ue5_at_least(ue5_version::kDataResources)) {
        summary.data_resource_offset = -1;
    }

    // Build final summary blob.
    std::uint64_t saved_hash_offset = 0;
    std::vector<std::uint8_t> summary_blob;
    {
        BinaryWriter writer(swapped);
        status = write_package_summary(writer, summary, &saved_hash_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        summary_blob = writer.take_bytes();
    }
    if (summary_blob.size() != summary_length) {
        return std::unexpected(make_error(
            ErrorCategory::internal_error,
            "Summary placeholder length does not match final summary length"));
    }
    summary.saved_hash_offset = saved_hash_offset;

    // Build final export table, registry and thumbnail blobs with final offsets.
    std::vector<std::uint8_t> exports_blob;
    {
        BinaryWriter writer(swapped);
        status = final_exports.write(writer, summary.versions);
        if (!status) {
            return std::unexpected(status.error());
        }
        exports_blob = writer.take_bytes();
    }
    if (exports_blob.size() != blobs.exports_placeholder.size()) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Export table length changed between passes"));
    }

    std::vector<std::uint8_t> registry_blob;
    if (blobs.has_registry) {
        BinaryWriter writer(swapped);
        status = blobs.registry.write(writer, summary.versions, offsets.registry_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        registry_blob = writer.take_bytes();
        if (registry_blob.size() != blobs.registry_placeholder.size()) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "Registry blob length changed"));
        }
    }
    std::vector<std::uint8_t> thumbnail_blob;
    if (blobs.has_thumbnail && !using_original_layout) {
        BinaryWriter writer(swapped);
        status = blobs.thumbnails.write(writer, offsets.thumbnail_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        thumbnail_blob = writer.take_bytes();
        if (thumbnail_blob.size() != blobs.thumbnail_placeholder.size()) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "Thumbnail blob length changed"));
        }
    }

    // Build header bytes.
    std::vector<std::uint8_t> header;
    if (using_original_layout) {
        if (package.summary.total_header_size <= 0 ||
            static_cast<std::size_t>(package.summary.total_header_size) >
                package.original_bytes.size()) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Original header range is invalid"));
        }
        header.assign(package.original_bytes.begin(),
                      package.original_bytes.begin() +
                          static_cast<std::ptrdiff_t>(package.summary.total_header_size));
    } else {
        header.assign(static_cast<std::size_t>(offsets.total_header_size), 0);
    }
    if (summary_blob.size() > header.size()) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "Summary exceeds header buffer"));
    }
    std::copy(summary_blob.begin(), summary_blob.end(), header.begin());
    const auto write_at = [&](std::uint64_t offset, const std::vector<std::uint8_t>& blob) {
        if (blob.empty()) {
            return;
        }
        if (offset > header.size() || blob.size() > header.size() - offset) {
            return;
        }
        std::copy(blob.begin(), blob.end(),
                  header.begin() + static_cast<std::ptrdiff_t>(offset));
    };
    if (using_original_layout && package.offset_table.present) {
        // Offset table bytes remain untouched in the copied original header;
        // any relocation that would invalidate them was rejected earlier.
        (void)0;
    }
    write_at(offsets.name_offset, blobs.names);
    if (blobs.has_soft_paths_field) {
        write_at(offsets.soft_path_offset, blobs.soft_paths);
    }
    if (blobs.has_gatherable_field) {
        write_at(offsets.gatherable_offset, blobs.gatherable);
    }
    if (blobs.has_metadata_field) {
        write_at(offsets.metadata_offset, blobs.metadata);
    }
    write_at(offsets.import_offset, blobs.imports);
    write_at(offsets.export_offset, exports_blob);
    if (blobs.depends_present) {
        write_at(offsets.depends_offset, blobs.depends);
    }
    if (blobs.has_soft_refs_field) {
        write_at(offsets.soft_ref_offset, blobs.soft_refs);
    }
    if (blobs.has_searchable_field) {
        write_at(offsets.searchable_offset, blobs.searchable);
    }
    if (blobs.has_ith_field) {
        write_at(offsets.ith_offset, blobs.ith);
    }
    if (blobs.has_thumbnail && !using_original_layout) {
        write_at(offsets.thumbnail_offset, thumbnail_blob);
    }
    if (blobs.has_registry) {
        write_at(offsets.registry_offset, registry_blob);
    }
    if (blobs.has_world_tile) {
        write_at(offsets.world_tile_offset, blobs.world_tile);
    }
    if (blobs.has_preload_blob) {
        write_at(offsets.preload_offset, blobs.preload);
    }

    // Build output body.
    std::vector<std::uint8_t> output;
    output.reserve(static_cast<std::size_t>(new_end_tag_offset) + 4U + 1024U);
    output.insert(output.end(), header.begin(), header.end());

    BinaryWriter tag_writer(swapped);
    tag_writer.write_u32(kPackageFileTag);
    const std::vector<std::uint8_t> end_tag_bytes = tag_writer.bytes();

    if (preserve_tail_positions) {
        const std::uint64_t old_header_size =
            static_cast<std::uint64_t>(package.summary.total_header_size);
        const std::uint64_t old_end_tag = package.end_tag_offset;
        if (old_header_size > package.original_bytes.size() ||
            old_end_tag > package.original_bytes.size() || old_end_tag < old_header_size) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "Original tail range is invalid"));
        }
        output.insert(output.end(),
                      package.original_bytes.begin() +
                          static_cast<std::ptrdiff_t>(old_header_size),
                      package.original_bytes.begin() +
                          static_cast<std::ptrdiff_t>(old_end_tag));
        for (std::size_t index = 0; index < final_exports.entries().size(); ++index) {
            const std::int64_t offset = final_exports.entries()[index].serial_offset;
            const std::int64_t size = final_exports.entries()[index].serial_size;
            if (offset < 0 || size < 0 ||
                static_cast<std::uint64_t>(offset) < new_header_size ||
                static_cast<std::uint64_t>(offset) + static_cast<std::uint64_t>(size) >
                    output.size()) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation, "Export payload range is invalid"));
            }
            std::copy(payloads[index].begin(), payloads[index].end(),
                      output.begin() + static_cast<std::ptrdiff_t>(offset));
        }
        output.insert(output.end(), end_tag_bytes.begin(), end_tag_bytes.end());
        if (package.has_trailer) {
            const std::uint64_t old_toc =
                static_cast<std::uint64_t>(package.summary.payload_toc_offset);
            if (old_toc > package.original_bytes.size() ||
                old_toc != output.size()) {
                return std::unexpected(make_error(ErrorCategory::preservation,
                                                  "Original trailer offset is inconsistent"));
            }
            output.insert(output.end(),
                          package.original_bytes.begin() +
                              static_cast<std::ptrdiff_t>(old_toc),
                          package.original_bytes.end());
        }
    } else {
        for (std::size_t index = 0; index < final_exports.entries().size(); ++index) {
            const std::uint64_t expected = static_cast<std::uint64_t>(
                final_exports.entries()[index].serial_offset);
            if (output.size() != expected) {
                return std::unexpected(
                    make_error(ErrorCategory::internal_error, "Export offset assembly mismatch"));
            }
            output.insert(output.end(), payloads[index].begin(), payloads[index].end());
        }
        if (output.size() != new_bulk_start - pre_bulk_gap.size()) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Bulk start assembly mismatch"));
        }
        output.insert(output.end(), pre_bulk_gap.begin(), pre_bulk_gap.end());
        if (output.size() != new_bulk_start) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "Bulk gap assembly mismatch"));
        }
        output.insert(output.end(), bulk_region.begin(), bulk_region.end());
        if (output.size() != new_end_tag_offset) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "End tag offset assembly mismatch"));
        }
        output.insert(output.end(), end_tag_bytes.begin(), end_tag_bytes.end());
        if (package.has_trailer) {
            const std::uint64_t old_toc =
                static_cast<std::uint64_t>(package.summary.payload_toc_offset);
            if (old_toc > package.original_bytes.size()) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation, "Original trailer range is invalid"));
            }
            output.insert(output.end(),
                          package.original_bytes.begin() +
                              static_cast<std::ptrdiff_t>(old_toc),
                          package.original_bytes.end());
        }
    }

    if (summary.has_saved_hash) {
        if (saved_hash_offset + 20U > output.size() ||
            saved_hash_offset + 20U > static_cast<std::uint64_t>(summary.total_header_size)) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "SavedHash field is outside output"));
        }
        for (std::size_t index = 0; index < 20; ++index) {
            output[static_cast<std::size_t>(saved_hash_offset) + index] = 0;
        }
        const std::uint64_t hash_end =
            (summary.payload_toc_offset > 0)
                ? static_cast<std::uint64_t>(summary.payload_toc_offset)
                : static_cast<std::uint64_t>(output.size());
        if (hash_end > output.size() || hash_end < saved_hash_offset + 20U) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "SavedHash coverage range is invalid"));
        }
        const std::array<std::uint8_t, 20> digest = blake3_20(
            std::span<const std::uint8_t>(output.data(), static_cast<std::size_t>(hash_end)));
        std::copy(digest.begin(), digest.end(),
                  output.begin() + static_cast<std::ptrdiff_t>(saved_hash_offset));
    }

    WriteResult result;
    result.byte_identical_to_source =
        source && output == package.original_bytes;
    result.bytes = std::move(output);

    if (options.verify_after_write) {
        OpenOptions open_options;
        open_options.verify_saved_hash = options.verify_saved_hash && summary.has_saved_hash;
        open_options.source_name = "<serialized-package>";
        ValueResult<Package> reparsed = load_package_from_memory(result.bytes, open_options);
        if (!reparsed) {
            return std::unexpected(make_error(
                ErrorCategory::internal_error,
                "Serialized package failed self-validation (" +
                    std::string(error_category_name(reparsed.error().category)) + "): " +
                    reparsed.error().message));
        }
    }
    return result;
}

} // namespace libuasset
