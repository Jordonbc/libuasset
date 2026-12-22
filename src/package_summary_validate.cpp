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
/** Serialized size of the package end tag immediately before a trailer. */
constexpr std::uint64_t kPackageEndTagSize = 4U;

/** Builds a malformed summary validation error with structured fields. */
Error validation_error(std::string message, std::string path, std::string limit) {
    Error error = make_error(ErrorCategory::malformed_structure, std::move(message), "summary");
    error.path = std::move(path);
    error.limit = std::move(limit);
    return error;
}

/** Validates that a positive table count has a nonzero section offset. */
Status validate_count_offset(std::int32_t count, std::int32_t offset, std::string_view field) {
    if (count > 0 && offset == 0) {
        return std::unexpected(validation_error(
            std::string(field) + " is 0 while its summary count is " + std::to_string(count),
            std::string(field), "nonzero-required-for-positive-count"));
    }
    return {};
}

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
    /** Summary table count and offset pair checked for consistency. */
    struct CountOffsetField {
        std::string_view field;
        std::int32_t count;
        std::int32_t offset;
    };
    const CountOffsetField count_offsets[] = {
        {"NameOffset", summary.name_count, summary.name_offset},
        {"SoftObjectPathsOffset", summary.soft_object_paths_count,
         summary.soft_object_paths_offset},
        {"GatherableTextDataOffset", summary.gatherable_text_data_count,
         summary.gatherable_text_data_offset},
        {"ExportOffset", summary.export_count, summary.export_offset},
        {"ImportOffset", summary.import_count, summary.import_offset},
        {"SoftPackageReferencesOffset", summary.soft_package_references_count,
         summary.soft_package_references_offset},
        {"ImportTypeHierarchiesOffset", summary.import_type_hierarchies_count,
         summary.import_type_hierarchies_offset},
        {"PreloadDependencyOffset", summary.preload_dependency_count,
         summary.preload_dependency_offset},
    };
    for (const CountOffsetField& entry : count_offsets) {
        const Status status = validate_count_offset(entry.count, entry.offset, entry.field);
        if (!status) {
            return status;
        }
    }
    if (summary.bulk_data_start_offset < 0 ||
        static_cast<std::uint64_t>(summary.bulk_data_start_offset) > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "BulkDataStartOffset is outside file bounds", "summary"));
    }
    if (summary.bulk_data_start_offset != 0 &&
        static_cast<std::uint64_t>(summary.bulk_data_start_offset) <
            static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(validation_error(
            "BulkDataStartOffset " + std::to_string(summary.bulk_data_start_offset) +
                " precedes TotalHeaderSize " + std::to_string(summary.total_header_size),
            "summary.BulkDataStartOffset", "minimum=TotalHeaderSize"));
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
    };
    for (const HeaderOffsetField& field : header_offsets) {
        const Status status = validate_header_section_offset(summary, field.value, field.name);
        if (!status) {
            return status;
        }
    }
    // Specifications/09-Dependencies.md section 5.2: count values below 1,
    // including the uncooked -1 sentinel and count 0, mean the preload array
    // is absent and PreloadDependencyOffset is ignored.
    if (summary.preload_dependency_count > 0) {
        const Status preload_offset_status = validate_header_section_offset(
            summary, summary.preload_dependency_offset, "PreloadDependencyOffset");
        if (!preload_offset_status) {
            return preload_offset_status;
        }
    }
    if (summary.payload_toc_offset > 0) {
        const std::uint64_t trailer_offset =
            static_cast<std::uint64_t>(summary.payload_toc_offset);
        if (trailer_offset > file_size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "PayloadTocOffset is beyond end of file",
                                              "summary"));
        }
        const std::uint64_t minimum_trailer_offset =
            static_cast<std::uint64_t>(summary.total_header_size) + kPackageEndTagSize;
        if (trailer_offset < minimum_trailer_offset) {
            return std::unexpected(validation_error(
                "PayloadTocOffset " + std::to_string(summary.payload_toc_offset) +
                    " overlaps the header or leaves no room for the preceding end tag",
                "summary.PayloadTocOffset", "minimum=TotalHeaderSize+4"));
        }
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
