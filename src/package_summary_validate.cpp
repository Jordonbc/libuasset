#include "package_summary.h"

#include <limits>
#include <string>
#include <string_view>

namespace libuasset {

namespace {

/** Size of the SavedHash digest in bytes. */
constexpr std::uint64_t kSavedHashSize = 20U;
/** Sentinel stored for absent offsets and counts in the summary. */
constexpr std::int32_t kAbsentOffsetSentinel = -1;

Status validate_header_section_offset(const PackageSummary& summary, std::int32_t offset,
                                      std::string_view field) {
    if (offset < 0) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       std::string("Negative ") + std::string(field) + " " + std::to_string(offset),
                       std::string(field)));
    }
    if (offset == 0) {
        return {};
    }
    const std::uint64_t value = static_cast<std::uint64_t>(offset);
    if (value < summary.summary_end_offset ||
        value > static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(field) + " " + std::to_string(offset) +
                " is outside the header section bounds",
            std::string(field), value));
    }
    return {};
}

} // namespace

Status validate_package_summary(const PackageSummary& summary, std::uint64_t file_size,
                                const ParseLimits& limits, Diagnostics& diagnostics) {
    (void)limits;
    if (summary.summary_end_offset > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary extends beyond file size", "summary"));
    }
    if (summary.total_header_size < 0 ||
        static_cast<std::uint64_t>(summary.total_header_size) > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TotalHeaderSize " +
                                              std::to_string(summary.total_header_size) +
                                              " is outside file size",
                                          "summary"));
    }
    if (summary.summary_end_offset > static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary end offset exceeds TotalHeaderSize", "summary"));
    }
    if (summary.name_count < 0 || summary.export_count < 0 || summary.import_count < 0 ||
        summary.soft_object_paths_count < 0 || summary.gatherable_text_data_count < 0 ||
        summary.soft_package_references_count < 0 || summary.import_type_hierarchies_count < 0 ||
        summary.cell_export_count < 0 || summary.cell_import_count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary contains a negative table count", "summary"));
    }
    if (summary.names_referenced_from_export_data_count < 0 ||
        summary.names_referenced_from_export_data_count > summary.name_count) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "NamesReferencedFromExportDataCount is outside [0, NameCount]", "summary"));
    }
    if (summary.preload_dependency_count < kAbsentOffsetSentinel) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "PreloadDependencyCount is below the -1 sentinel",
                                          "summary"));
    }
    if (summary.bulk_data_start_offset < 0 ||
        static_cast<std::uint64_t>(summary.bulk_data_start_offset) > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "BulkDataStartOffset is outside file bounds", "summary"));
    }
    struct HeaderOffsetField {
        std::string_view name;
        std::int32_t value;
    };
    const HeaderOffsetField header_offsets[] = {
        {"NameOffset", summary.name_offset},
        {"SoftObjectPathsOffset", summary.soft_object_paths_offset},
        {"GatherableTextDataOffset", summary.gatherable_text_data_offset},
        {"ExportOffset", summary.export_offset},
        {"ImportOffset", summary.import_offset},
        {"CellExportOffset", summary.cell_export_offset},
        {"CellImportOffset", summary.cell_import_offset},
        {"MetaDataOffset", summary.metadata_offset},
        {"DependsOffset", summary.depends_offset},
        {"SoftPackageReferencesOffset", summary.soft_package_references_offset},
        {"SearchableNamesOffset", summary.searchable_names_offset},
        {"ThumbnailTableOffset", summary.thumbnail_table_offset},
        {"ImportTypeHierarchiesOffset", summary.import_type_hierarchies_offset},
        {"AssetRegistryDataOffset", summary.asset_registry_data_offset},
        {"WorldTileInfoDataOffset", summary.world_tile_info_data_offset},
        {"PreloadDependencyOffset", summary.preload_dependency_offset},
    };
    for (const HeaderOffsetField& field : header_offsets) {
        const Status status = validate_header_section_offset(summary, field.value, field.name);
        if (!status) {
            return status;
        }
    }
    if (summary.payload_toc_offset > 0 &&
        static_cast<std::uint64_t>(summary.payload_toc_offset) > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "PayloadTocOffset is beyond end of file", "summary"));
    }
    if (summary.has_saved_hash && summary.saved_hash_offset + kSavedHashSize >
                                      static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SavedHash field lies outside header", "summary"));
    }
    if (summary.cell_export_count != 0 || summary.cell_import_count != 0) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Non-empty Verse cell import/export tables are present; their payload layout is not "
            "specified by the supplied specification",
            "summary"));
    }
    (void)diagnostics;
    return {};
}

} // namespace libuasset
