// SPDX-License-Identifier: MPL-2.0

#include "package/package_summary.h"

#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "format/saved_hash.h"
#include "package/package_util.h"

namespace libuasset {

namespace {

/** Sentinel stored for absent offsets and counts in the summary. */
constexpr std::int32_t GAbsentOffsetSentinel = -1;
/** Serialized size of the package end tag immediately before a trailer. */
constexpr std::uint64_t GPackageEndTagSize = 4U;
/** Serialized size of a 32-bit summary field. */
constexpr std::uint64_t GUint32SizeBytes = 4U;
/** Serialized size of a 64-bit summary field. */
constexpr std::uint64_t GUint64SizeBytes = 8U;
/** Serialized size of a GUID summary field. */
constexpr std::uint64_t GGuidSizeBytes = 16U;
/** Serialized size of the SavedHash summary field. */
constexpr std::uint64_t GSavedHashSizeBytes = 20U;
/** Serialized size of one generation record. */
constexpr std::uint64_t GGenerationRecordSizeBytes = 8U;
/** Serialized size of one legacy compressed chunk record. */
constexpr std::uint64_t GCompressedChunkSizeBytes = 16U;
/** Fixed serialized size of an engine version before its branch string. */
constexpr std::uint64_t GEngineVersionFixedSizeBytes = 10U;
/** Serialized size of one modern custom-version container entry. */
constexpr std::uint64_t GModernCustomVersionEntrySizeBytes = 20U;
/** Serialized size of one legacy tagged custom-version entry. */
constexpr std::uint64_t GLegacyTaggedCustomVersionEntrySizeBytes = 8U;
/** Legacy file version value omitting the LegacyUE3Version field. */
constexpr std::int32_t GLegacyVersionWithoutUE3Field = -4;
/** Legacy file version above which texture allocations are serialized. */
constexpr std::int32_t GLegacyVersionWithTextureAllocations = -7;
/** Legacy file version with no custom-version container. */
constexpr std::int32_t GLegacyNoCustomVersions = -1;
/** Legacy file version with tagged integer custom-version entries. */
constexpr std::int32_t GLegacyTaggedCustomVersions = -2;
/** Legacy file version at and below which modern GUID custom entries are used. */
constexpr std::int32_t GLegacyGuidOnlyThreshold = -6;
/** Number of hexadecimal digits in a formatted uint32. */
constexpr int GHexU32Digits = 8;
/** Bits per hexadecimal digit. */
constexpr unsigned GHexNibbleBits = 4U;
/** Mask selecting one hexadecimal digit. */
constexpr std::uint32_t GHexNibbleMask = 0xFU;

/** Serialized summary field offsets needed for structured diagnostics. */
struct SummaryFieldOffsets {
    /** Offset of the PackageFlags field. */
    std::uint64_t package_flags = 0;
    /** Offset of the CellExportCount field when serialized. */
    std::uint64_t cell_export_count = 0;
    /** Offset of the CellImportCount field when serialized. */
    std::uint64_t cell_import_count = 0;
    /** Offset of the CompressionFlags field. */
    std::uint64_t compression_flags = 0;
    /** Offset of the CompressedChunks count field. */
    std::uint64_t compressed_chunks = 0;
    /** Offset of the DataResourceOffset field when serialized. */
    std::uint64_t data_resource = 0;
};

/** Formats a uint32 as eight lowercase hexadecimal digits. */
std::string format_hex_u32(std::uint32_t value) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out(static_cast<std::size_t>(GHexU32Digits), '0');
    for (int index = GHexU32Digits - 1; index >= 0; --index) {
        out[static_cast<std::size_t>(GHexU32Digits - 1 - index)] =
            kDigits[(value >> (static_cast<unsigned>(index) * GHexNibbleBits)) & GHexNibbleMask];
    }
    return out;
}

/** Returns the serialized byte length of the custom-version container. */
std::uint64_t custom_version_container_wire_size(const PackageSummary& summary) {
    const std::int32_t legacy_version = summary.versions.legacy_file_version;
    const std::uint64_t count = summary.custom_versions.size();
    if (legacy_version == GLegacyNoCustomVersions) {
        return 0U;
    }
    if (legacy_version <= GLegacyGuidOnlyThreshold) {
        return GUint32SizeBytes + count * GModernCustomVersionEntrySizeBytes;
    }
    if (legacy_version == GLegacyTaggedCustomVersions) {
        return GUint32SizeBytes + count * GLegacyTaggedCustomVersionEntrySizeBytes;
    }
    if (legacy_version <= GLegacyTaggedCustomVersions) {
        std::uint64_t size = GUint32SizeBytes;
        for (const CustomVersionEntry& entry : summary.custom_versions.entries()) {
            const FString friendly =
                entry.has_friendly_name ? entry.friendly_name : FString::empty();
            size += GModernCustomVersionEntrySizeBytes + serialized_fstring_size(friendly);
        }
        return size;
    }
    return 0U;
}

/** Returns the serialized byte length of one engine version. */
std::uint64_t engine_version_wire_size(const EngineVersion& version) {
    return GEngineVersionFixedSizeBytes + serialized_fstring_size(version.branch);
}

/**
 * Recomputes serialized summary field offsets from the parsed summary values.
 *
 * The summary parser retains parsed values and gates rather than raw byte
 * offsets for every field. This replay mirrors its field order so validation
 * diagnostics can still report the exact offset of the field being rejected.
 */
SummaryFieldOffsets compute_summary_field_offsets(const PackageSummary& summary) {
    SummaryFieldOffsets offsets;
    const PackageFileVersion& versions = summary.versions;
    std::uint64_t cursor = 0U;
    cursor += GUint32SizeBytes; // package tag
    cursor += GUint32SizeBytes; // raw LegacyFileVersion
    if (versions.legacy_file_version != GLegacyVersionWithoutUE3Field) {
        cursor += GUint32SizeBytes; // LegacyUE3Version
    }
    cursor += GUint32SizeBytes; // FileVersionUE4
    if (versions.ue5_field_present) {
        cursor += GUint32SizeBytes; // FileVersionUE5
    }
    cursor += GUint32SizeBytes; // FileVersionLicenseeUE
    if (summary.has_saved_hash) {
        cursor += GSavedHashSizeBytes + GUint32SizeBytes;
    }
    cursor += custom_version_container_wire_size(summary);
    if (!summary.has_saved_hash) {
        cursor += GUint32SizeBytes; // TotalHeaderSize
    }
    cursor += serialized_fstring_size(summary.package_name);
    offsets.package_flags = cursor;
    cursor += GUint32SizeBytes; // PackageFlags
    cursor += GUint32SizeBytes; // NameCount
    cursor += GUint32SizeBytes; // NameOffset
    if (versions.ue5 >= ue5_version::kAddSoftObjectPathList) {
        cursor += 2U * GUint32SizeBytes; // SoftObjectPathsCount/Offset
    }
    if (!summary.is_filter_editor_only() && versions.ue4 >= ue4_version::kLocalizationId) {
        cursor += serialized_fstring_size(summary.localization_id);
    }
    if (versions.ue4 >= ue4_version::kSerializeTextInPackages) {
        cursor += 2U * GUint32SizeBytes; // GatherableTextDataCount/Offset
    }
    cursor += 2U * GUint32SizeBytes; // ExportCount/ExportOffset
    cursor += 2U * GUint32SizeBytes; // ImportCount/ImportOffset
    if (versions.ue5 >= ue5_version::kVerseCells) {
        offsets.cell_export_count = cursor;
        cursor += GUint32SizeBytes; // CellExportCount
        cursor += GUint32SizeBytes; // CellExportOffset
        offsets.cell_import_count = cursor;
        cursor += 2U * GUint32SizeBytes; // CellImportCount/CellImportOffset
    }
    if (versions.ue5 >= ue5_version::kMetadataSerializationOffset) {
        cursor += GUint32SizeBytes; // MetaDataOffset
    }
    cursor += GUint32SizeBytes; // DependsOffset
    if (versions.ue4 >= ue4_version::kSoftPackageReferences) {
        cursor += 2U * GUint32SizeBytes; // SoftPackageReferencesCount/Offset
    }
    if (versions.ue4 >= ue4_version::kSearchableNames) {
        cursor += GUint32SizeBytes; // SearchableNamesOffset
    }
    cursor += GUint32SizeBytes; // ThumbnailTableOffset
    if (versions.ue5 >= ue5_version::kImportTypeHierarchies) {
        cursor += 2U * GUint32SizeBytes; // ImportTypeHierarchiesCount/Offset
    }
    if (!summary.has_saved_hash) {
        cursor += GGuidSizeBytes; // Legacy Guid
    }
    if (!summary.is_filter_editor_only() && versions.ue4 >= ue4_version::kPackageOwner) {
        cursor += GGuidSizeBytes; // PersistentGuid
        if (versions.ue4 < ue4_version::kNonOuterPackageImport) {
            cursor += GGuidSizeBytes; // OwnerPersistentGuid
        }
    }
    cursor += GUint32SizeBytes; // GenerationCount
    cursor += static_cast<std::uint64_t>(summary.generations.size()) * GGenerationRecordSizeBytes;
    if (versions.ue4 >= ue4_version::kEngineVersionObject) {
        cursor += engine_version_wire_size(summary.saved_by_engine_version);
        if (versions.ue4 >= ue4_version::kCompatibleEngineVersion) {
            cursor += engine_version_wire_size(summary.compatible_with_engine_version);
        }
    } else {
        cursor += GUint32SizeBytes; // legacy engine changelist
    }
    offsets.compression_flags = cursor;
    cursor += GUint32SizeBytes; // CompressionFlags
    offsets.compressed_chunks = cursor;
    cursor += GUint32SizeBytes; // CompressedChunks count
    cursor +=
        static_cast<std::uint64_t>(summary.compressed_chunks.size()) * GCompressedChunkSizeBytes;
    cursor += GUint32SizeBytes; // PackageSource
    cursor += GUint32SizeBytes; // AdditionalPackagesToCook count
    for (const FString& entry : summary.additional_packages_to_cook) {
        cursor += serialized_fstring_size(entry);
    }
    if (versions.legacy_file_version > GLegacyVersionWithTextureAllocations) {
        cursor += GUint32SizeBytes; // NumTextureAllocations
    }
    cursor += GUint32SizeBytes; // AssetRegistryDataOffset
    cursor += GUint64SizeBytes; // BulkDataStartOffset
    if (versions.ue4 >= ue4_version::kWorldLevelInfo) {
        cursor += GUint32SizeBytes; // WorldTileInfoDataOffset
    }
    if (versions.ue4 >= ue4_version::kChunkIdsArray) {
        cursor += GUint32SizeBytes; // ChunkIDs count
        cursor += static_cast<std::uint64_t>(summary.chunk_ids.size()) * GUint32SizeBytes;
    } else if (versions.ue4 >= ue4_version::kAddedChunkId) {
        cursor += GUint32SizeBytes; // legacy ChunkID
    }
    if (versions.ue4 >= ue4_version::kPreloadDependencies) {
        cursor += 2U * GUint32SizeBytes; // PreloadDependencyCount/Offset
    }
    if (versions.ue5 >= ue5_version::kNamesReferencedFromExportData) {
        cursor += GUint32SizeBytes; // NamesReferencedFromExportDataCount
    }
    if (versions.ue5 >= ue5_version::kPayloadToc) {
        cursor += GUint64SizeBytes; // PayloadTocOffset
    }
    if (versions.ue5 >= ue5_version::kDataResources) {
        offsets.data_resource = cursor;
    }
    return offsets;
}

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
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string(field) + " " + std::to_string(offset) +
                                              " is outside the header section bounds",
                                          std::string(field), value));
    }
    return {};
}

/** Checks that a table count and offset pair is plausible for layout probing. */
bool plausible_count_offset_pair(std::int32_t count, std::int32_t offset,
                                 std::uint64_t minimum_offset, const ParseLimits& limits) noexcept {
    if (count < 0 || static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return false;
    }
    if (count > 0 && (offset <= 0 || static_cast<std::uint64_t>(offset) <= minimum_offset)) {
        return false;
    }
    return true;
}

/**
 * Probes whether the summary fields following PackageFlags are present in the
 * layout that assumes PKG_FilterEditorOnly omitted its gated fields.
 */
bool peek_summary_layout(BinaryReader reader, const PackageSummary& summary, bool fields_present,
                         const ParseLimits& limits, std::uint64_t minimum_offset) {
    if (fields_present) {
        const ValueResult<FString> localization = reader.read_fstring(limits);
        if (!localization) {
            return false;
        }
    }
    std::int32_t gatherable_count = 0;
    std::int32_t gatherable_offset = 0;
    if (summary.versions.ue4 >= ue4_version::kSerializeTextInPackages) {
        if (!reader.read_i32(gatherable_count) || !reader.read_i32(gatherable_offset)) {
            return false;
        }
    }
    std::int32_t export_count = 0;
    std::int32_t export_offset = 0;
    std::int32_t import_count = 0;
    std::int32_t import_offset = 0;
    if (!reader.read_i32(export_count) || !reader.read_i32(export_offset) ||
        !reader.read_i32(import_count) || !reader.read_i32(import_offset)) {
        return false;
    }
    return plausible_count_offset_pair(gatherable_count, gatherable_offset, minimum_offset,
                                       limits) &&
           plausible_count_offset_pair(export_count, export_offset, minimum_offset, limits) &&
           plausible_count_offset_pair(import_count, import_offset, minimum_offset, limits);
}

} // namespace

bool summary_filter_fields_present_after_flags(const PackageSummary& summary, BinaryReader& reader,
                                               const ParseLimits& limits) {
    if (!summary.is_filter_editor_only() || summary.versions.ue4 < ue4_version::kLocalizationId) {
        return false;
    }
    const std::uint64_t minimum_offset = reader.position();
    const bool filtered_plausible =
        peek_summary_layout(reader, summary, false, limits, minimum_offset);
    const bool full_plausible = peek_summary_layout(reader, summary, true, limits, minimum_offset);
    return full_plausible && !filtered_plausible;
}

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
    if (summary.preload_dependency_count < GAbsentOffsetSentinel) {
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
        const std::uint64_t trailer_offset = static_cast<std::uint64_t>(summary.payload_toc_offset);
        if (trailer_offset > file_size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "PayloadTocOffset is beyond end of file", "summary"));
        }
        const std::uint64_t minimum_trailer_offset =
            static_cast<std::uint64_t>(summary.total_header_size) + GPackageEndTagSize;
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
    const SummaryFieldOffsets offsets = compute_summary_field_offsets(summary);
    const std::uint32_t unsupported_flags = summary.package_flags & package_flags::kForbiddenMask;
    if (unsupported_flags != 0U) {
        const std::string flag_names = describe_unsupported_package_flags(unsupported_flags);
        const std::string flag_limit =
            "unsupported-mask=0x" + format_hex_u32(package_flags::kForbiddenMask);
        const ErrorCategory category =
            (unsupported_flags & package_flags::kUnversionedProperties) != 0U
                ? ErrorCategory::unsupported_unversioned
                : ErrorCategory::unsupported_cooked;
        Error error = make_error(category,
                                 "PackageFlags 0x" + format_hex_u32(summary.package_flags) +
                                     " contains unsupported flags: " + flag_names,
                                 "summary", offsets.package_flags);
        error.path = "summary.PackageFlags";
        error.limit = flag_limit;
        return std::unexpected(std::move(error));
    }
    if (summary.compression_flags != 0U) {
        Error error = make_error(
            ErrorCategory::unsupported_compression,
            "Legacy package-level CompressionFlags is nonzero (0x" +
                format_hex_u32(summary.compression_flags) +
                "); supported packages use 0 and the specification does not enumerate valid "
                "compression masks",
            "summary", offsets.compression_flags);
        error.path = "summary.CompressionFlags";
        error.limit = "required=0";
        return std::unexpected(std::move(error));
    }
    if (!summary.compressed_chunks.empty()) {
        Error error = make_error(ErrorCategory::unsupported_compression,
                                 "Non-empty legacy CompressedChunks array is unsupported (count " +
                                     std::to_string(summary.compressed_chunks.size()) + ")",
                                 "summary", offsets.compressed_chunks);
        error.path = "summary.CompressedChunks";
        error.limit = "count=0";
        return std::unexpected(std::move(error));
    }
    if (summary.data_resource_offset < GAbsentOffsetSentinel) {
        Error error = make_error(ErrorCategory::malformed_structure,
                                 "DataResourceOffset is below the -1 absent sentinel (" +
                                     std::to_string(summary.data_resource_offset) + ")",
                                 "summary", offsets.data_resource);
        error.path = "summary.DataResourceOffset";
        error.limit = "absent-sentinel=-1|0";
        return std::unexpected(std::move(error));
    }
    if (summary.data_resource_offset > 0) {
        Error error = make_error(ErrorCategory::unsupported_cooked,
                                 "DataResourceOffset is positive (" +
                                     std::to_string(summary.data_resource_offset) +
                                     "), indicating a cooked-only data resource table",
                                 "summary", offsets.data_resource);
        error.path = "summary.DataResourceOffset";
        error.limit = "absent-sentinel=-1|0";
        return std::unexpected(std::move(error));
    }
    if (summary.cell_export_count != 0 || summary.cell_import_count != 0) {
        const bool export_nonempty = summary.cell_export_count != 0;
        Error error = make_error(
            ErrorCategory::unsupported_operation,
            "Non-empty Verse cell import/export tables are present (CellExportCount=" +
                std::to_string(summary.cell_export_count) +
                ", CellImportCount=" + std::to_string(summary.cell_import_count) +
                "); their payload layout is not specified by the supplied specification",
            "summary", export_nonempty ? offsets.cell_export_count : offsets.cell_import_count);
        error.path = export_nonempty ? "summary.CellExportCount" : "summary.CellImportCount";
        error.limit = "count=0";
        return std::unexpected(std::move(error));
    }
    (void)diagnostics;
    return {};
}

} // namespace libuasset
