// SPDX-License-Identifier: MPL-2.0

#include "package/package_section_inspection.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "core/ascii_case.h"
#include "format/binary_io.h"
#include "format/section_util.h"
#include "package/package.h"
#include "package/package_summary.h"
#include "package/package_tables.h"
#include "package/package_validation.h"

namespace libuasset {

namespace {

/** Minimum input size accepted before summary parsing. */
constexpr std::uint64_t GMinimumPackageSize = 32U;
/** Serialized trailing package end-tag size in bytes. */
constexpr std::uint64_t GPackageEndTagSize = 4U;
/** Serialized size of one int32 field in bytes. */
constexpr std::uint64_t GInt32Size = 4U;

/** Returns caller-requested named section bits as an unsigned mask. */
std::uint32_t requested_table_mask() noexcept {
    return kInspectionNames | kInspectionImports | kInspectionExports | kInspectionDepends |
           kInspectionPreloadDependencies | kInspectionSoftPackageReferences |
           kInspectionSoftObjectPaths | kInspectionSearchableNames |
           kInspectionImportTypeHierarchies | kInspectionGatherableText |
           kInspectionPackageMetadata | kInspectionWorldTileInfo | kInspectionThumbnails |
           kInspectionAssetRegistry | kInspectionOffsetTable | kInspectionTrailer;
}

/** Returns true when the named section bit is set in a mask. */
bool has_section(std::uint32_t mask, std::uint32_t section) noexcept {
    return (mask & section) != 0U;
}

/** Adds prerequisite table bits required to validate selected sections. */
std::uint32_t resolve_dependencies(std::uint32_t requested) noexcept {
    std::uint32_t effective = requested & requested_table_mask();
    if (has_section(effective, kInspectionExports)) {
        effective |= kInspectionImports | kInspectionPreloadDependencies;
    }
    if (has_section(effective, kInspectionPackageMetadata)) {
        effective |= kInspectionSoftObjectPaths;
    }
    if (has_section(effective, kInspectionImports) ||
        has_section(effective, kInspectionSoftPackageReferences) ||
        has_section(effective, kInspectionSoftObjectPaths) ||
        has_section(effective, kInspectionSearchableNames) ||
        has_section(effective, kInspectionImportTypeHierarchies) ||
        has_section(effective, kInspectionAssetRegistry)) {
        effective |= kInspectionNames;
    }
    return effective;
}

/** Computes the trailing ordinary end-tag offset from summary/file size. */
Status compute_end_tag_offset(const PackageSummary& summary, std::uint64_t file_size,
                              std::uint64_t& out_offset) {
    if (summary.payload_toc_offset > 0) {
        const std::uint64_t trailer_offset = static_cast<std::uint64_t>(summary.payload_toc_offset);
        if (trailer_offset < GPackageEndTagSize) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "PayloadTocOffset leaves no room for the package end tag", "summary",
                           trailer_offset));
        }
        out_offset = trailer_offset - GPackageEndTagSize;
        return {};
    }
    if (file_size < GPackageEndTagSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package is shorter than its trailing end tag",
                                          "end-tag"));
    }
    out_offset = file_size - GPackageEndTagSize;
    return {};
}

/** Validates outer-index bounds for an import-only selection. */
Status validate_selected_imports(const Package& package) {
    for (const ImportEntry& entry : package.imports) {
        const Status status =
            validate_package_index(entry.outer_index, package.summary.export_count,
                                   package.summary.import_count, "import OuterIndex", 0);
        if (!status) {
            return status;
        }
    }
    return {};
}

/** Reads and validates the selected flat summary preload dependency array. */
Status read_selected_preload_dependencies(Package& package, BinaryReader& reader,
                                          std::uint64_t header_limit, const ParseLimits& limits) {
    package.preload_dependencies.clear();
    const std::int32_t count = package.summary.preload_dependency_count;
    if (count <= 0) {
        return {};
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "PreloadDependencyCount exceeds configured limit",
                                          "preload-dependencies"));
    }
    const std::uint64_t offset =
        static_cast<std::uint64_t>(package.summary.preload_dependency_offset);
    const std::uint64_t byte_count = static_cast<std::uint64_t>(count) * GInt32Size;
    if (offset == 0U || offset > header_limit || byte_count > header_limit - offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Preload dependency array is outside header bounds",
                                          "preload-dependencies", offset));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "preload-dependencies", byte_count, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    package.preload_dependencies.resize(static_cast<std::size_t>(count));
    const std::int32_t export_count = package.summary.export_count;
    const std::int32_t import_count = package.summary.import_count;
    for (std::int32_t& dependency : package.preload_dependencies) {
        Status status = section_reader.read_i32(dependency);
        if (!status) {
            return status;
        }
        status =
            validate_package_index(dependency, export_count, import_count, "preload dependency",
                                   section_reader.position() - GInt32Size);
        if (!status) {
            return status;
        }
    }
    package.preload_range = SectionRange{offset, offset + byte_count, true};
    return {};
}

/** Identifies one active summary/header section start. */
struct ActiveSectionStart {
    std::uint64_t offset = 0U;
    std::uint32_t section = 0U;
};

/** Returns true when a summary locator points inside the header region. */
bool active_section_offset(std::int64_t offset, const PackageSummary& summary,
                           std::uint64_t header_limit) noexcept {
    if (offset <= 0) {
        return false;
    }
    const std::uint64_t value = static_cast<std::uint64_t>(offset);
    return value >= summary.summary_end_offset && value <= header_limit;
}

/** Collects active summary-declared starts preserving section identity. */
std::vector<ActiveSectionStart> collect_active_section_starts(const PackageSummary& summary,
                                                              std::uint64_t header_limit) {
    std::vector<ActiveSectionStart> starts;
    auto add = [&](std::int32_t offset, std::int32_t count, std::uint32_t section,
                   bool count_required) {
        if (count_required && count <= 0) {
            return;
        }
        if (active_section_offset(static_cast<std::int64_t>(offset), summary, header_limit)) {
            starts.push_back(ActiveSectionStart{static_cast<std::uint64_t>(offset), section});
        }
    };
    add(summary.name_offset, summary.name_count, kInspectionNames, true);
    add(summary.import_offset, summary.import_count, kInspectionImports, true);
    add(summary.export_offset, summary.export_count, kInspectionExports, true);
    add(summary.soft_package_references_offset, summary.soft_package_references_count,
        kInspectionSoftPackageReferences, true);
    add(summary.soft_object_paths_offset, summary.soft_object_paths_count,
        kInspectionSoftObjectPaths, true);
    add(summary.gatherable_text_data_offset, summary.gatherable_text_data_count,
        kInspectionGatherableText, true);
    add(summary.metadata_offset, 1, kInspectionPackageMetadata, false);
    add(summary.searchable_names_offset, 1, kInspectionSearchableNames, false);
    add(summary.import_type_hierarchies_offset, 1, kInspectionImportTypeHierarchies, false);
    add(summary.thumbnail_table_offset, 1, kInspectionThumbnails, false);
    add(summary.asset_registry_data_offset, 1, kInspectionAssetRegistry, false);
    if (summary.versions.ue4_at_least(ue4_version::kWorldLevelInfo)) {
        add(summary.world_tile_info_data_offset, 1, kInspectionWorldTileInfo, false);
    }
    add(summary.depends_offset, summary.export_count, kInspectionDepends, true);
    add(summary.preload_dependency_offset, summary.preload_dependency_count,
        kInspectionPreloadDependencies, true);
    if (active_section_offset(summary.legacy_unpacked.offset_table_offset, summary, header_limit)) {
        starts.push_back(ActiveSectionStart{
            static_cast<std::uint64_t>(summary.legacy_unpacked.offset_table_offset),
            kInspectionOffsetTable});
    }
    std::stable_sort(starts.begin(), starts.end(),
                     [](const ActiveSectionStart& left, const ActiveSectionStart& right) {
                         return left.offset < right.offset;
                     });
    return starts;
}

/** Flattens active starts for upper-bound and independently bounded readers. */
std::vector<std::uint64_t> flatten_section_starts(const std::vector<ActiveSectionStart>& active) {
    std::vector<std::uint64_t> starts;
    starts.reserve(active.size());
    for (const ActiveSectionStart& entry : active) {
        starts.push_back(entry.offset);
    }
    return starts;
}

/** Rejects any selection containing a distinct live section at a shared offset. */
Status reject_selected_aliases(const std::vector<ActiveSectionStart>& active,
                               std::uint32_t loaded_sections) {
    for (std::size_t group = 0U; group < active.size();) {
        std::size_t group_end = group + 1U;
        while (group_end < active.size() && active[group_end].offset == active[group].offset) {
            ++group_end;
        }
        if (group_end - group < 2U) {
            group = group_end;
            continue;
        }
        bool selected = false;
        bool distinct = false;
        for (std::size_t index = group; index < group_end; ++index) {
            selected = selected || has_section(loaded_sections, active[index].section);
            for (std::size_t other = index + 1U; other < group_end; ++other) {
                distinct = distinct || active[index].section != active[other].section;
            }
        }
        if (selected && distinct) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Selected inspection section aliases another active section at offset " +
                               std::to_string(active[group].offset),
                           "section-inspection", active[group].offset));
        }
        group = group_end;
    }
    return {};
}

/** Reads and validates the selected legacy offset table. */
Status read_selected_offset_table(Package& package, BinaryReader& reader,
                                  std::uint64_t header_limit,
                                  std::span<const ActiveSectionStart> active,
                                  std::span<const std::uint64_t> section_starts,
                                  std::uint64_t overflow_limit, const ParseLimits& limits) {
    const std::int64_t offset = package.summary.legacy_unpacked.offset_table_offset;
    if (offset <= 0) {
        return {};
    }
    const std::uint64_t table_offset = static_cast<std::uint64_t>(offset);
    if (table_offset < package.summary.summary_end_offset || table_offset > header_limit) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Packed offset-table location is outside the header",
                                          "offset-table", table_offset));
    }
    for (const ActiveSectionStart& entry : active) {
        if (entry.offset == table_offset && entry.section != kInspectionOffsetTable) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Packed offset-table location aliases another active section at offset " +
                    std::to_string(table_offset),
                "section-inspection", table_offset));
        }
    }
    const std::uint64_t table_limit =
        section_upper_bound(table_offset, header_limit, section_starts);
    return package.offset_table.read(reader, table_offset, table_limit, limits, package.diagnostics,
                                     overflow_limit, header_limit);
}

/** Reads and validates the selected package trailer using summary locating fields. */
Status read_selected_trailer(Package& package, BinaryReader& reader, std::uint64_t file_size,
                             const ParseLimits& limits) {
    if (package.summary.payload_toc_offset <= 0) {
        return {};
    }
    const std::uint64_t trailer_offset =
        static_cast<std::uint64_t>(package.summary.payload_toc_offset);
    if (trailer_offset < GPackageEndTagSize || trailer_offset > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "PayloadTocOffset is outside file bounds", "trailer",
                                          trailer_offset));
    }
    const std::uint64_t end_tag_offset = trailer_offset - GPackageEndTagSize;
    BinaryReader end_tag_reader;
    Status status =
        make_reader_at(reader, end_tag_offset, GPackageEndTagSize, "end-tag", end_tag_reader);
    if (!status) {
        return status;
    }
    std::uint32_t end_tag = 0U;
    status = end_tag_reader.read_u32(end_tag);
    if (!status) {
        return status;
    }
    if (end_tag != kPackageFileTag) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Ordinary package end tag precedes trailer but has invalid value", "end-tag",
                       end_tag_offset));
    }
    package.end_tag_offset = end_tag_offset;
    PackageTrailerInfo info;
    status = info.read(reader, trailer_offset, file_size, limits, package.diagnostics);
    if (!status) {
        return status;
    }
    package.trailer = std::move(info);
    package.has_trailer = true;
    return {};
}

ValueResult<SectionInspectionSnapshot>
inspect_package_sections_core(BinaryReader& reader, std::uint64_t file_size,
                              std::uint32_t requested_sections, const ParseLimits& limits) {
    const std::uint32_t allowed = requested_table_mask();
    if ((requested_sections & ~allowed) != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "section_flags contains bits outside the supported inspection selection mask",
            "section-inspection"));
    }
    if (file_size < GMinimumPackageSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package is shorter than the advisory 32-byte minimum",
                                          "summary", 0));
    }
    ValueResult<PackageSummary> summary_result =
        read_package_summary(reader, limits, SummaryReadOptions{false, {}, true});
    if (!summary_result) {
        return std::unexpected(summary_result.error());
    }
    Diagnostics diagnostics;
    Status status = validate_custom_version_container(summary_result->custom_versions, diagnostics);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = validate_package_summary(*summary_result, file_size, limits, diagnostics);
    if (!status) {
        return std::unexpected(status.error());
    }

    Package package;
    package.summary = std::move(*summary_result);
    package.byte_swapped = package.summary.byte_swapped;
    package.diagnostics.merge(diagnostics);
    const std::uint32_t loaded_sections = resolve_dependencies(requested_sections);
    const std::uint64_t header_limit =
        static_cast<std::uint64_t>(package.summary.total_header_size);
    const std::uint64_t ordinary_end_tag_offset =
        package.summary.payload_toc_offset > 0
            ? static_cast<std::uint64_t>(package.summary.payload_toc_offset) - GPackageEndTagSize
            : file_size - GPackageEndTagSize;

    if (has_section(loaded_sections, kInspectionTrailer)) {
        status = read_selected_trailer(package, reader, file_size, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    const std::vector<ActiveSectionStart> active_section_starts =
        collect_active_section_starts(package.summary, header_limit);
    const std::vector<std::uint64_t> section_starts = flatten_section_starts(active_section_starts);
    status = reject_selected_aliases(active_section_starts, loaded_sections);
    if (!status) {
        return std::unexpected(status.error());
    }

    if (has_section(loaded_sections, kInspectionOffsetTable)) {
        status = read_selected_offset_table(package, reader, header_limit, active_section_starts,
                                            section_starts, ordinary_end_tag_offset, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (has_section(loaded_sections, kInspectionNames)) {
        const std::uint64_t limit = section_upper_bound(
            static_cast<std::uint64_t>(package.summary.name_offset), header_limit, section_starts);
        std::uint64_t end_offset = 0U;
        status = package.names.read(reader, package.summary.name_count, package.summary.name_offset,
                                    package.summary.versions, limit, limits, package.diagnostics,
                                    end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.name_range = SectionRange{static_cast<std::uint64_t>(package.summary.name_offset),
                                          end_offset, package.summary.name_count != 0};
    }

    if (has_section(loaded_sections, kInspectionImports)) {
        const std::uint64_t limit =
            section_upper_bound(static_cast<std::uint64_t>(package.summary.import_offset),
                                header_limit, section_starts);
        std::uint64_t end_offset = 0U;
        status = package.imports.read(
            reader, package.summary.import_count, package.summary.import_offset,
            package.summary.versions, package.names, limit, limits, package.diagnostics, end_offset,
            package.summary.export_count, package.summary.is_filter_editor_only());
        if (!status) {
            return std::unexpected(status.error());
        }
        package.import_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.import_offset), end_offset,
                         package.summary.import_count != 0};
    }

    if (has_section(loaded_sections, kInspectionExports)) {
        const std::uint64_t limit =
            section_upper_bound(static_cast<std::uint64_t>(package.summary.export_offset),
                                header_limit, section_starts);
        std::uint64_t end_offset = 0U;
        status = package.exports.read(reader, package.summary.export_count,
                                      package.summary.export_offset, package.summary.versions,
                                      package.names, limit, limits, package.diagnostics, end_offset,
                                      package.summary.import_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.export_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.export_offset), end_offset,
                         package.summary.export_count != 0};
        status = compute_end_tag_offset(package.summary, file_size, package.end_tag_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (has_section(loaded_sections, kInspectionPreloadDependencies)) {
        const std::uint64_t limit = section_upper_bound(
            static_cast<std::uint64_t>(package.summary.preload_dependency_offset), header_limit,
            section_starts);
        status = read_selected_preload_dependencies(package, reader, limit, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (has_section(loaded_sections, kInspectionSoftPackageReferences)) {
        const std::uint64_t limit = section_upper_bound(
            static_cast<std::uint64_t>(package.summary.soft_package_references_offset),
            header_limit, section_starts);
        std::uint64_t end_offset = 0U;
        status = package.soft_package_references.read(
            reader, package.summary.soft_package_references_count,
            package.summary.soft_package_references_offset, package.names, limit, limits,
            package.diagnostics, end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.soft_ref_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.soft_package_references_offset),
                         end_offset, package.soft_package_references.present};
    }

    if (has_section(loaded_sections, kInspectionDepends)) {
        const std::uint64_t limit =
            section_upper_bound(static_cast<std::uint64_t>(package.summary.depends_offset),
                                header_limit, section_starts);
        std::uint64_t end_offset = 0U;
        status = package.depends_map.read(
            reader, package.summary.export_count, package.summary.depends_offset,
            package.summary.import_count, limit, limits, package.diagnostics, end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.depends_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.depends_offset), end_offset,
                         package.depends_map.present};
    }

    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (has_section(loaded_sections, kInspectionSoftObjectPaths)) {
        const std::uint64_t limit = section_upper_bound(
            static_cast<std::uint64_t>(package.summary.soft_object_paths_offset), header_limit,
            section_starts);
        std::uint64_t end_offset = 0U;
        status = package.soft_object_paths.read(reader, package.summary.soft_object_paths_count,
                                                package.summary.soft_object_paths_offset, versions,
                                                package.names, limit, limits, package.diagnostics,
                                                end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.soft_path_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.soft_object_paths_offset),
                         end_offset, package.summary.soft_object_paths_count != 0};
    }

    if (has_section(loaded_sections, kInspectionGatherableText)) {
        const std::uint64_t limit = section_upper_bound(
            static_cast<std::uint64_t>(package.summary.gatherable_text_data_offset), header_limit,
            section_starts);
        status = package.gatherable_text.read(reader, package.summary.gatherable_text_data_count,
                                              package.summary.gatherable_text_data_offset, versions,
                                              limit, limits, package.diagnostics,
                                              package.summary.is_filter_editor_only());
        if (!status) {
            return std::unexpected(status.error());
        }
        package.gatherable_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.gatherable_text_data_offset),
                         package.gatherable_text.end_offset, package.gatherable_text.present};
    }

    if (has_section(loaded_sections, kInspectionPackageMetadata)) {
        const std::uint64_t limit =
            section_upper_bound(static_cast<std::uint64_t>(package.summary.metadata_offset),
                                header_limit, section_starts);
        status =
            package.metadata.read(reader, package.summary.metadata_offset, versions, package.names,
                                  package.soft_object_paths, limit, limits, package.diagnostics);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.metadata_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.metadata_offset),
                         package.metadata.end_offset, package.metadata.present};
    }

    if (has_section(loaded_sections, kInspectionSearchableNames)) {
        const std::uint64_t limit =
            section_upper_bound(static_cast<std::uint64_t>(package.summary.searchable_names_offset),
                                header_limit, section_starts);
        status = package.searchable_names.read(
            reader, static_cast<std::uint64_t>(package.summary.searchable_names_offset),
            package.summary.export_count, package.summary.import_count, package.names, limit,
            limits, package.diagnostics);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.searchable_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.searchable_names_offset),
                         package.searchable_names.end_offset, package.searchable_names.present};
    }

    if (has_section(loaded_sections, kInspectionImportTypeHierarchies)) {
        const std::uint64_t limit = section_upper_bound(
            static_cast<std::uint64_t>(package.summary.import_type_hierarchies_offset),
            header_limit, section_starts);
        status = package.import_type_hierarchies.read(
            reader, package.summary.import_type_hierarchies_offset,
            package.summary.import_type_hierarchies_count, package.summary.export_count,
            package.summary.import_count, package.names, limit, limits, package.diagnostics);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.ith_range = SectionRange{
            static_cast<std::uint64_t>(package.summary.import_type_hierarchies_offset),
            package.import_type_hierarchies.end_offset, package.import_type_hierarchies.present};
    }

    if (has_section(loaded_sections, kInspectionThumbnails)) {
        const std::uint64_t limit =
            section_upper_bound(static_cast<std::uint64_t>(package.summary.thumbnail_table_offset),
                                header_limit, section_starts);
        const std::uint64_t payload_lower_limit = package.name_range.present
                                                      ? package.name_range.offset
                                                      : package.summary.summary_end_offset;
        status =
            package.thumbnails.read(reader, package.summary.thumbnail_table_offset, limit, limits,
                                    package.diagnostics, section_starts, payload_lower_limit);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.thumbnail_table_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.thumbnail_table_offset),
                         package.thumbnails.end_offset, package.thumbnails.present};
        for (const ThumbnailTableEntry& entry : package.thumbnails.entries) {
            package.thumbnail_payload_ranges.push_back(
                SectionRange{entry.original_payload_offset,
                             entry.original_payload_offset + entry.original_payload_size, true});
        }
    }

    if (has_section(loaded_sections, kInspectionAssetRegistry)) {
        status = package.asset_registry.read(
            reader, package.summary.asset_registry_data_offset, package.summary.versions,
            package.summary.import_count, package.summary.soft_package_references_count,
            package.names, header_limit, limits, package.diagnostics, false, section_starts,
            package.summary.summary_end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.registry_main_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.asset_registry_data_offset),
                         package.asset_registry.end_offset, package.asset_registry.present};
        if (package.asset_registry.dependency.present) {
            package.registry_dep_range =
                SectionRange{package.asset_registry.dependency.offset,
                             package.asset_registry.dependency.end_offset, true};
        }
    }

    if (has_section(loaded_sections, kInspectionWorldTileInfo) &&
        package.summary.versions.ue4_at_least(ue4_version::kWorldLevelInfo) &&
        package.summary.world_tile_info_data_offset != 0) {
        const std::uint64_t limit = section_upper_bound(
            static_cast<std::uint64_t>(package.summary.world_tile_info_data_offset), header_limit,
            section_starts);
        status = package.world_tile_info.read(reader, package.summary.world_tile_info_data_offset,
                                              package.summary.versions, limit, limits,
                                              package.diagnostics);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.world_tile_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.world_tile_info_data_offset),
                         package.world_tile_info.end_offset, package.world_tile_info.present};
    }

    OffsetTableValidationScope offset_scope;
    offset_scope.name = has_section(loaded_sections, kInspectionNames);
    offset_scope.soft_object_paths = has_section(loaded_sections, kInspectionSoftObjectPaths);
    offset_scope.gatherable_text = has_section(loaded_sections, kInspectionGatherableText);
    offset_scope.imports = has_section(loaded_sections, kInspectionImports);
    offset_scope.exports = has_section(loaded_sections, kInspectionExports);
    offset_scope.depends = has_section(loaded_sections, kInspectionDepends);
    offset_scope.soft_package_references =
        has_section(loaded_sections, kInspectionSoftPackageReferences);
    offset_scope.export_payloads = has_section(loaded_sections, kInspectionExports);
    offset_scope.bulk_data = has_section(loaded_sections, kInspectionExports);
    status = validate_header_section_ranges(package, offset_scope);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (has_section(loaded_sections, kInspectionExports)) {
        status = validate_object_graph(package);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = validate_preload_dependencies(package);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = validate_export_ranges(package, file_size);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else if (has_section(loaded_sections, kInspectionImports)) {
        status = validate_selected_imports(package);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    SectionInspectionSnapshot snapshot;
    snapshot.requested_sections = requested_sections;
    snapshot.loaded_sections = loaded_sections;
    snapshot.file_size = file_size;
    snapshot.summary = std::move(package.summary);
    snapshot.names = std::move(package.names);
    snapshot.imports = package.imports.take_entries();
    snapshot.exports = package.exports.take_entries();
    snapshot.depends_export_dependencies = std::move(package.depends_map.export_dependencies);
    snapshot.preload_dependencies = std::move(package.preload_dependencies);
    snapshot.soft_package_references = std::move(package.soft_package_references.references);
    snapshot.soft_object_paths = std::move(package.soft_object_paths.entries);
    snapshot.searchable_names = std::move(package.searchable_names.entries);
    snapshot.import_type_hierarchies = std::move(package.import_type_hierarchies.entries);
    snapshot.gatherable_text = std::move(package.gatherable_text.entries);
    snapshot.metadata = std::move(package.metadata);
    snapshot.thumbnails = std::move(package.thumbnails.entries);
    snapshot.asset_registry = std::move(package.asset_registry);
    snapshot.world_tile_info = std::move(package.world_tile_info);
    snapshot.offset_table = std::move(package.offset_table);
    snapshot.trailer = std::move(package.trailer);
    snapshot.diagnostic_count = static_cast<std::uint32_t>(package.diagnostics.items().size());
    return snapshot;
}

} // namespace

ValueResult<SectionInspectionSnapshot> inspect_package_sections(std::span<const std::uint8_t> bytes,
                                                                std::uint32_t requested_sections,
                                                                const ParseLimits& limits) {
    BinaryReader reader(bytes);
    return inspect_package_sections_core(reader, static_cast<std::uint64_t>(bytes.size()),
                                         requested_sections, limits);
}

ValueResult<SectionInspectionSnapshot>
inspect_package_sections_source(const std::shared_ptr<const ByteSource>& source,
                                std::uint32_t requested_sections, const ParseLimits& limits) {
    if (source == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Inspection byte source must be non-NULL",
                                          "section-inspection"));
    }
    BinaryReader reader(source, 0U, source->size());
    return inspect_package_sections_core(reader, source->size(), requested_sections, limits);
}

bool resolve_inspection_name(const SectionInspectionSnapshot& snapshot, const NameRef& reference,
                             std::string& out) {
    ValueResult<std::string> resolved = snapshot.names.resolve_utf8(reference);
    if (!resolved) {
        return false;
    }
    out = std::move(*resolved);
    return true;
}

bool snapshot_is_none(const SectionInspectionSnapshot& snapshot, const NameRef& reference) {
    return snapshot.names.is_none(reference);
}

std::string format_inspection_soft_object_path(const SectionInspectionSnapshot& snapshot,
                                               const SoftObjectPath& path) {
    if (path.variant == SoftObjectPath::Variant::legacy_fstring_only) {
        return path.legacy_full_path.to_utf8();
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        std::string result;
        if (resolve_inspection_name(snapshot, path.legacy_asset_path, result)) {
            const std::string sub = path.legacy_sub_path.to_utf8();
            if (!sub.empty()) {
                result.push_back(':');
                result += sub;
            }
        }
        return result;
    }
    const bool package_none = snapshot_is_none(snapshot, path.package_name);
    const bool asset_none = snapshot_is_none(snapshot, path.asset_name);
    if (package_none && asset_none && path.sub_path.bytes.empty()) {
        return {};
    }
    std::string result;
    if (!package_none) {
        (void)resolve_inspection_name(snapshot, path.package_name, result);
    }
    if (!asset_none) {
        std::string asset;
        if (resolve_inspection_name(snapshot, path.asset_name, asset)) {
            if (!result.empty()) {
                result.push_back('.');
            }
            result += asset;
        }
    }
    if (!path.sub_path.bytes.empty()) {
        result.push_back(':');
        result += path.sub_path.bytes;
    }
    return result;
}

} // namespace libuasset
