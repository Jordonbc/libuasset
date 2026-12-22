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

Status validate_non_negative_offset(std::int32_t offset, std::string_view field) {
    if (offset < 0) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       std::string("Negative ") + std::string(field) + " " + std::to_string(offset),
                       std::string(field)));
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
    Status status = validate_non_negative_offset(summary.name_offset, "NameOffset");
    if (!status) {
        return status;
    }
    status =
        validate_non_negative_offset(summary.soft_object_paths_offset, "SoftObjectPathsOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.gatherable_text_data_offset,
                                          "GatherableTextDataOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.export_offset, "ExportOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.import_offset, "ImportOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.cell_export_offset, "CellExportOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.cell_import_offset, "CellImportOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.metadata_offset, "MetaDataOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.depends_offset, "DependsOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.soft_package_references_offset,
                                          "SoftPackageReferencesOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.searchable_names_offset, "SearchableNamesOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.thumbnail_table_offset, "ThumbnailTableOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.import_type_hierarchies_offset,
                                          "ImportTypeHierarchiesOffset");
    if (!status) {
        return status;
    }
    status =
        validate_non_negative_offset(summary.asset_registry_data_offset, "AssetRegistryDataOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.world_tile_info_data_offset,
                                          "WorldTileInfoDataOffset");
    if (!status) {
        return status;
    }
    if (summary.preload_dependency_count >= 1) {
        status = validate_non_negative_offset(summary.preload_dependency_offset,
                                              "PreloadDependencyOffset");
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
