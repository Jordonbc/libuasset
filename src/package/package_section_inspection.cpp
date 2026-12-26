#include "package/package_section_inspection.h"

#include <cctype>
#include <cstdint>
#include <span>
#include <utility>

#include "format/binary_io.h"
#include "format/section_util.h"
#include "package/package.h"
#include "package/package_summary.h"
#include "package/package_tables.h"
#include "package/package_validation.h"

namespace libuasset {

namespace {

/** Minimum input size accepted before summary parsing. */
constexpr std::uint64_t kMinimumPackageSize = 32U;
/** Serialized trailing package end-tag size in bytes. */
constexpr std::uint64_t kPackageEndTagSize = 4U;
/** Serialized size of one int32 field in bytes. */
constexpr std::uint64_t kInt32Size = 4U;

/** Returns caller-requested named section bits as an unsigned mask. */
std::uint32_t requested_table_mask() noexcept {
    return static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_IMPORTS) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_EXPORTS) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_DEPENDS) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_OBJECT_PATHS) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_SEARCHABLE_NAMES) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_GATHERABLE_TEXT) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_PACKAGE_METADATA) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_WORLD_TILE_INFO) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_THUMBNAILS) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_ASSET_REGISTRY) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_OFFSET_TABLE) |
           static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER);
}

/** Returns true when the named section bit is set in a mask. */
bool has_section(std::uint32_t mask, uasset_inspection_section_flags section) noexcept {
    return (mask & static_cast<std::uint32_t>(section)) != 0U;
}

/** Adds prerequisite table bits required to validate selected sections. */
std::uint32_t resolve_dependencies(std::uint32_t requested) noexcept {
    std::uint32_t effective = requested & requested_table_mask();
    if (has_section(effective, UASSET_INSPECTION_EXPORTS)) {
        effective |= static_cast<std::uint32_t>(UASSET_INSPECTION_IMPORTS) |
                     static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES);
    }
    if (has_section(effective, UASSET_INSPECTION_PACKAGE_METADATA)) {
        effective |= static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_OBJECT_PATHS);
    }
    if (has_section(effective, UASSET_INSPECTION_IMPORTS) ||
        has_section(effective, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES) ||
        has_section(effective, UASSET_INSPECTION_SOFT_OBJECT_PATHS) ||
        has_section(effective, UASSET_INSPECTION_SEARCHABLE_NAMES) ||
        has_section(effective, UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES) ||
        has_section(effective, UASSET_INSPECTION_ASSET_REGISTRY)) {
        effective |= static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES);
    }
    return effective;
}

/** Computes the trailing ordinary end-tag offset from summary/file size. */
Status compute_end_tag_offset(const PackageSummary& summary, std::uint64_t file_size,
                              std::uint64_t& out_offset) {
    if (summary.payload_toc_offset > 0) {
        const std::uint64_t trailer_offset = static_cast<std::uint64_t>(summary.payload_toc_offset);
        if (trailer_offset < kPackageEndTagSize) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "PayloadTocOffset leaves no room for the package end tag", "summary",
                           trailer_offset));
        }
        out_offset = trailer_offset - kPackageEndTagSize;
        return {};
    }
    if (file_size < kPackageEndTagSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package is shorter than its trailing end tag",
                                          "end-tag"));
    }
    out_offset = file_size - kPackageEndTagSize;
    return {};
}

/** Validates outer-index bounds for an import-only selection. */
Status validate_selected_imports(const Package& package) {
    for (const ImportEntry& entry : package.imports.entries()) {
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
    const std::uint64_t byte_count = static_cast<std::uint64_t>(count) * kInt32Size;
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
                                   section_reader.position() - kInt32Size);
        if (!status) {
            return status;
        }
    }
    package.preload_range = SectionRange{offset, offset + byte_count, true};
    return {};
}

/** Reads and validates the selected legacy offset table. */
Status read_selected_offset_table(Package& package, BinaryReader& reader,
                                  std::uint64_t header_limit, const ParseLimits& limits) {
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
    return package.offset_table.read(reader, table_offset, header_limit, limits,
                                     package.diagnostics);
}

/** Reads and validates the selected package trailer using summary locating fields. */
Status read_selected_trailer(Package& package, BinaryReader& reader, std::uint64_t file_size,
                             const ParseLimits& limits) {
    if (package.summary.payload_toc_offset <= 0) {
        return {};
    }
    const std::uint64_t trailer_offset =
        static_cast<std::uint64_t>(package.summary.payload_toc_offset);
    if (trailer_offset < kPackageEndTagSize || trailer_offset > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "PayloadTocOffset is outside file bounds", "trailer",
                                          trailer_offset));
    }
    const std::uint64_t end_tag_offset = trailer_offset - kPackageEndTagSize;
    BinaryReader end_tag_reader;
    Status status =
        make_reader_at(reader, end_tag_offset, kPackageEndTagSize, "end-tag", end_tag_reader);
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

} // namespace

ValueResult<SectionInspectionSnapshot> inspect_package_sections(std::span<const std::uint8_t> bytes,
                                                                std::uint32_t requested_sections,
                                                                const ParseLimits& limits) {
    const std::uint32_t allowed = requested_table_mask();
    if ((requested_sections & ~allowed) != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "section_flags contains bits outside the supported inspection selection mask",
            "section-inspection"));
    }
    const std::uint64_t file_size = static_cast<std::uint64_t>(bytes.size());
    if (file_size < kMinimumPackageSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package is shorter than the advisory 32-byte minimum",
                                          "summary", 0));
    }
    BinaryReader reader(bytes);
    ValueResult<PackageSummary> summary_result =
        read_package_summary(reader, limits, SummaryReadOptions{false, {}});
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

    if (has_section(loaded_sections, UASSET_INSPECTION_TRAILER)) {
        status = read_selected_trailer(package, reader, file_size, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_OFFSET_TABLE)) {
        status = read_selected_offset_table(package, reader, header_limit, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_NAMES)) {
        std::uint64_t end_offset = 0U;
        status = package.names.read(reader, package.summary.name_count, package.summary.name_offset,
                                    package.summary.versions, header_limit, limits,
                                    package.diagnostics, end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.name_range = SectionRange{static_cast<std::uint64_t>(package.summary.name_offset),
                                          end_offset, package.summary.name_count != 0};
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_IMPORTS)) {
        std::uint64_t end_offset = 0U;
        status = package.imports.read(reader, package.summary.import_count,
                                      package.summary.import_offset, package.summary.versions,
                                      package.names, header_limit, limits, package.diagnostics,
                                      end_offset, package.summary.is_filter_editor_only());
        if (!status) {
            return std::unexpected(status.error());
        }
        package.import_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.import_offset), end_offset,
                         package.summary.import_count != 0};
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_EXPORTS)) {
        std::uint64_t end_offset = 0U;
        status = package.exports.read(reader, package.summary.export_count,
                                      package.summary.export_offset, package.summary.versions,
                                      package.names, header_limit, limits, package.diagnostics,
                                      end_offset);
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

    if (has_section(loaded_sections, UASSET_INSPECTION_PRELOAD_DEPENDENCIES)) {
        status = read_selected_preload_dependencies(package, reader, header_limit, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES)) {
        std::uint64_t end_offset = 0U;
        status = package.soft_package_references.read(
            reader, package.summary.soft_package_references_count,
            package.summary.soft_package_references_offset, package.names, header_limit, limits,
            package.diagnostics, end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.soft_ref_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.soft_package_references_offset),
                         end_offset, package.soft_package_references.present};
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_DEPENDS)) {
        std::uint64_t end_offset = 0U;
        status = package.depends_map.read(
            reader, package.summary.export_count, package.summary.depends_offset,
            package.summary.import_count, header_limit, limits, package.diagnostics, end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.depends_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.depends_offset), end_offset,
                         package.depends_map.present};
    }

    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (has_section(loaded_sections, UASSET_INSPECTION_SOFT_OBJECT_PATHS)) {
        std::uint64_t end_offset = 0U;
        status = package.soft_object_paths.read(reader, package.summary.soft_object_paths_count,
                                                package.summary.soft_object_paths_offset, versions,
                                                package.names, header_limit, limits,
                                                package.diagnostics, end_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.soft_path_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.soft_object_paths_offset),
                         end_offset, package.summary.soft_object_paths_count != 0};
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_GATHERABLE_TEXT)) {
        status = package.gatherable_text.read(reader, package.summary.gatherable_text_data_count,
                                              package.summary.gatherable_text_data_offset, versions,
                                              header_limit, limits, package.diagnostics,
                                              package.summary.is_filter_editor_only());
        if (!status) {
            return std::unexpected(status.error());
        }
        package.gatherable_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.gatherable_text_data_offset),
                         package.gatherable_text.end_offset, package.gatherable_text.present};
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_PACKAGE_METADATA)) {
        status = package.metadata.read(reader, package.summary.metadata_offset, versions,
                                       package.names, package.soft_object_paths, header_limit,
                                       limits, package.diagnostics);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.metadata_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.metadata_offset),
                         package.metadata.end_offset, package.metadata.present};
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_SEARCHABLE_NAMES)) {
        status = package.searchable_names.read(
            reader, static_cast<std::uint64_t>(package.summary.searchable_names_offset),
            package.summary.export_count, package.summary.import_count, package.names, header_limit,
            limits, package.diagnostics);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.searchable_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.searchable_names_offset),
                         package.searchable_names.end_offset, package.searchable_names.present};
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES)) {
        status = package.import_type_hierarchies.read(
            reader, package.summary.import_type_hierarchies_offset,
            package.summary.import_type_hierarchies_count, package.summary.export_count,
            package.summary.import_count, package.names, header_limit, limits, package.diagnostics);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.ith_range = SectionRange{
            static_cast<std::uint64_t>(package.summary.import_type_hierarchies_offset),
            package.import_type_hierarchies.end_offset, package.import_type_hierarchies.present};
    }

    if (has_section(loaded_sections, UASSET_INSPECTION_THUMBNAILS)) {
        status = package.thumbnails.read(reader, package.summary.thumbnail_table_offset,
                                         header_limit, limits, package.diagnostics);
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

    if (has_section(loaded_sections, UASSET_INSPECTION_ASSET_REGISTRY)) {
        status = package.asset_registry.read(
            reader, package.summary.asset_registry_data_offset, package.summary.versions,
            package.summary.import_count, package.summary.soft_package_references_count,
            package.names, header_limit, limits, package.diagnostics);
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

    if (has_section(loaded_sections, UASSET_INSPECTION_WORLD_TILE_INFO) &&
        package.summary.versions.ue4_at_least(ue4_version::kWorldLevelInfo) &&
        package.summary.world_tile_info_data_offset != 0) {
        status = package.world_tile_info.read(reader, package.summary.world_tile_info_data_offset,
                                              package.summary.versions, header_limit, limits,
                                              package.diagnostics);
        if (!status) {
            return std::unexpected(status.error());
        }
        package.world_tile_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.world_tile_info_data_offset),
                         package.world_tile_info.end_offset, package.world_tile_info.present};
    }

    OffsetTableValidationScope offset_scope;
    offset_scope.name = has_section(loaded_sections, UASSET_INSPECTION_NAMES);
    offset_scope.soft_object_paths = has_section(loaded_sections, UASSET_INSPECTION_SOFT_OBJECT_PATHS);
    offset_scope.gatherable_text = has_section(loaded_sections, UASSET_INSPECTION_GATHERABLE_TEXT);
    offset_scope.imports = has_section(loaded_sections, UASSET_INSPECTION_IMPORTS);
    offset_scope.exports = has_section(loaded_sections, UASSET_INSPECTION_EXPORTS);
    offset_scope.depends = has_section(loaded_sections, UASSET_INSPECTION_DEPENDS);
    offset_scope.soft_package_references =
        has_section(loaded_sections, UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES);
    offset_scope.export_payloads = has_section(loaded_sections, UASSET_INSPECTION_EXPORTS);
    offset_scope.bulk_data = has_section(loaded_sections, UASSET_INSPECTION_EXPORTS);
    status = validate_header_section_ranges(package, offset_scope);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (has_section(loaded_sections, UASSET_INSPECTION_EXPORTS)) {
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
    } else if (has_section(loaded_sections, UASSET_INSPECTION_IMPORTS)) {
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
    snapshot.names = std::move(package.names.entries());
    snapshot.imports = std::move(package.imports.entries());
    snapshot.exports = std::move(package.exports.entries());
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

bool resolve_inspection_name(const SectionInspectionSnapshot& snapshot, const NameRef& reference,
                             std::string& out) {
    if (reference.index < 0 || static_cast<std::size_t>(reference.index) >= snapshot.names.size()) {
        return false;
    }
    out = snapshot.names[static_cast<std::size_t>(reference.index)].name.to_utf8();
    if (reference.number != 0) {
        out.push_back('_');
        out += std::to_string(reference.number);
    }
    return true;
}

bool snapshot_is_none(const SectionInspectionSnapshot& snapshot, const NameRef& reference) {
    if (reference.index < 0 || reference.number != 0 ||
        static_cast<std::size_t>(reference.index) >= snapshot.names.size()) {
        return false;
    }
    const std::string text =
        snapshot.names[static_cast<std::size_t>(reference.index)].name.to_utf8();
    constexpr const char* kNoneName = "None";
    if (text.size() != 4U) {
        return false;
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        const unsigned char left = static_cast<unsigned char>(text[index]);
        const unsigned char right = static_cast<unsigned char>(kNoneName[index]);
        if (std::tolower(left) != std::tolower(right)) {
            return false;
        }
    }
    return true;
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
