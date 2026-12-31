// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"

namespace libuasset {

/**
 * Per-generation export/name counts stored in the package summary.
 */
struct GenerationInfo {
    /** Export count recorded for the generation. */
    std::int32_t export_count = 0;
    /** Name count recorded for the generation. */
    std::int32_t name_count = 0;

    friend bool operator==(const GenerationInfo& left, const GenerationInfo& right) = default;
};

/**
 * Legacy compressed-chunk descriptor stored in the package summary.
 */
struct CompressedChunk {
    /** Uncompressed data offset. */
    std::int32_t uncompressed_offset = 0;
    /** Uncompressed data size in bytes. */
    std::int32_t uncompressed_size = 0;
    /** Compressed data offset. */
    std::int32_t compressed_offset = 0;
    /** Compressed data size in bytes. */
    std::int32_t compressed_size = 0;

    friend bool operator==(const CompressedChunk& left, const CompressedChunk& right) = default;
};

/**
 * Parsed package summary header (Specifications/03-Package-Summary.md).
 *
 * Fields reflect serialized summary values, including offsets/sizes used for
 * validation and preservation. Version-gated fields are only populated when
 * present in the source.
 */
struct PackageSummary {
    /** Package file tag; kPackageFileTag normally, or swapped form. */
    std::uint32_t tag = kPackageFileTag;
    /** True when the summary was read in byte-swapped form. */
    bool byte_swapped = false;

    /** Raw legacy file version integer before unpacking. */
    std::int32_t raw_legacy_file_version = kCurrentLegacyFileVersion;
    /** Unpacked legacy file version and optional offset table location. */
    LegacyFileVersionUnpacked legacy_unpacked;
    /** Global package file versions (legacy, UE4, UE5, licensee). */
    PackageFileVersion versions;
    /** Custom version GUID/value entries. */
    CustomVersionContainer custom_versions;

    /** True when the summary carries a SavedHash field. */
    bool has_saved_hash = true;
    /** Stored 20-byte Blake3 SavedHash digest. */
    std::array<std::uint8_t, 20> saved_hash{};
    /** File offset of the SavedHash field. */
    std::uint64_t saved_hash_offset = 0;

    /** True when a legacy GUID field is present. */
    bool has_legacy_guid = false;
    /** Legacy package GUID value. */
    Guid legacy_guid;
    /** True when the persistent GUID field is present. */
    bool has_persistent_guid = false;
    /** Persistent package GUID value. */
    Guid persistent_guid;
    /** True when the owner persistent GUID field is present. */
    bool has_owner_persistent_guid = false;
    /** Owner persistent GUID value. */
    Guid owner_persistent_guid;

    /** Total serialized header size in bytes. */
    std::int32_t total_header_size = 0;
    /** Package name string. */
    FString package_name;
    /** Raw package flags. */
    std::uint32_t package_flags = 0;

    /** Name table entry count. */
    std::int32_t name_count = 0;
    /** Name table file offset. */
    std::int32_t name_offset = 0;
    /** Soft object path entry count. */
    std::int32_t soft_object_paths_count = 0;
    /** Soft object path table file offset. */
    std::int32_t soft_object_paths_offset = 0;
    /** Localization ID string. */
    FString localization_id;
    /** Gatherable text entry count. */
    std::int32_t gatherable_text_data_count = 0;
    /** Gatherable text section file offset. */
    std::int32_t gatherable_text_data_offset = 0;
    /** Export table entry count. */
    std::int32_t export_count = 0;
    /** Export table file offset. */
    std::int32_t export_offset = 0;
    /** Import table entry count. */
    std::int32_t import_count = 0;
    /** Import table file offset. */
    std::int32_t import_offset = 0;
    /** Cell export count (UE5). */
    std::int32_t cell_export_count = 0;
    /** Cell export offset (UE5). */
    std::int32_t cell_export_offset = 0;
    /** Cell import count (UE5). */
    std::int32_t cell_import_count = 0;
    /** Cell import offset (UE5). */
    std::int32_t cell_import_offset = 0;
    /** Localization metadata section file offset. */
    std::int32_t metadata_offset = 0;
    /** Depends map file offset. */
    std::int32_t depends_offset = 0;
    /** Soft package reference count. */
    std::int32_t soft_package_references_count = 0;
    /** Soft package reference list file offset. */
    std::int32_t soft_package_references_offset = 0;
    /** Searchable names section file offset. */
    std::int32_t searchable_names_offset = 0;
    /** Thumbnail table file offset. */
    std::int32_t thumbnail_table_offset = 0;
    /** Import type hierarchy entry count. */
    std::int32_t import_type_hierarchies_count = 0;
    /** Import type hierarchy section file offset. */
    std::int32_t import_type_hierarchies_offset = 0;

    /** Number of recorded generation entries. */
    std::int32_t generation_count = 0;
    /** Generation info entries. */
    std::vector<GenerationInfo> generations;

    /** True when saved_by_engine_version is serialized. */
    bool has_saved_by_engine_version = false;
    /** Engine version that saved the package. */
    EngineVersion saved_by_engine_version;
    /** True when legacy engine changelist is serialized separately. */
    bool has_legacy_engine_changelist = false;
    /** Legacy engine changelist value. */
    std::int32_t engine_changelist = 0;
    /** True when compatible_with_engine_version is serialized. */
    bool has_compatible_with_engine_version = false;
    /** Engine version the package is compatible with. */
    EngineVersion compatible_with_engine_version;
    /** True when the raw saved-by engine version was captured from source bytes. */
    bool has_raw_saved_by_engine_version = false;
    /** Stored saved-by engine version before historical licensee-bit correction. */
    EngineVersion raw_saved_by_engine_version;
    /** True when the raw compatible engine version was captured from source bytes. */
    bool has_raw_compatible_with_engine_version = false;
    /** Stored compatible engine version before historical licensee-bit correction. */
    EngineVersion raw_compatible_with_engine_version;

    /** Legacy compression flags; nonzero is unsupported for writing. */
    std::uint32_t compression_flags = 0;
    /** Legacy compressed chunk descriptors; nonempty is unsupported. */
    std::vector<CompressedChunk> compressed_chunks;
    /** Package source discriminator. */
    std::uint32_t package_source = 0;

    /** Additional packages requested for cooking. */
    std::vector<FString> additional_packages_to_cook;
    /** True when num_texture_allocations is serialized. */
    bool has_num_texture_allocations = false;
    /** Legacy texture allocation count. */
    std::int32_t num_texture_allocations = 0;

    /** Asset registry data file offset. */
    std::int32_t asset_registry_data_offset = 0;
    /** Bulk data start file offset, or negative when absent. */
    std::int64_t bulk_data_start_offset = 0;
    /** World tile info data file offset. */
    std::int32_t world_tile_info_data_offset = 0;
    /** True when a legacy chunk ID field is present. */
    bool has_legacy_chunk_id = false;
    /** Legacy chunk ID value. */
    std::int32_t legacy_chunk_id = 0;
    /** Chunk IDs associated with the package. */
    std::vector<std::int32_t> chunk_ids;
    /** Preload dependency count, or -1 when the field is absent. */
    std::int32_t preload_dependency_count = -1;
    /** Preload dependency list file offset. */
    std::int32_t preload_dependency_offset = 0;
    /** Count of names referenced from export data. */
    std::int32_t names_referenced_from_export_data_count = 0;
    /** Payload TOC file offset, or negative when absent. */
    std::int64_t payload_toc_offset = -1;
    /** Data resource offset, or negative when absent. */
    std::int32_t data_resource_offset = -1;

    /** End offset of the serialized summary within the package buffer. */
    std::uint64_t summary_end_offset = 0;
    /** Offset of the trailing package file tag in the source buffer. */
    std::uint64_t end_tag_offset = 0;

    /**
     * Serialized field offsets captured during parsing for deterministic
     * validation diagnostics. Offsets are relative to the start of the summary
     * (the package buffer); zero when the field was not serialized or when the
     * summary was not produced by the parser.
     */
    struct ParsedFieldOffsets {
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
    /** Field offsets captured from the source bytes during parsing. */
    ParsedFieldOffsets parsed_field_offsets;

    /** Returns package flags with transient bits masked out. */
    std::uint32_t effective_package_flags() const noexcept {
        return package_flags & ~package_flags::kTransientMask;
    }
    /** Returns true when the filter-editor-only flag is set. */
    bool is_filter_editor_only() const noexcept {
        return (package_flags & package_flags::kFilterEditorOnly) != 0;
    }
};

/**
 * Options controlling summary parsing.
 */
struct SummaryReadOptions {
    /** True to verify the stored SavedHash during summary/package load. */
    bool verify_saved_hash = false;
    /** Source label prefixed into error messages. */
    std::string source_name;
    /** True to reject oversized TotalHeaderSize immediately during decoding. */
    bool strict_total_header_size = false;
};

/**
 * Reads and parses a package summary from the reader.
 *
 * @param reader Reader positioned at the start of the package summary.
 * @param limits Parsing limits for untrusted input.
 * @param options Source/verification options.
 * @return Parsed summary or Error describing the failure.
 */
ValueResult<PackageSummary> read_package_summary(BinaryReader& reader, const ParseLimits& limits,
                                                 const SummaryReadOptions& options);

/**
 * Probes the filtered-summary layout after the header prefix.
 *
 * @param summary Partially decoded summary locator state.
 * @param reader Reader positioned at the filtered-layout probe point.
 * @param limits Bounded parsing limits.
 * @param strict_boundaries True to share discovered active locator bounds across
 *        filtered and unfiltered probe candidates.
 * @return True when unfiltered fields are present, false when filtered, or Error
 *         on I/O or strict boundary crossing.
 */
ValueResult<bool> summary_filter_fields_present_after_flags(const PackageSummary& summary,
                                                            BinaryReader& reader,
                                                            const ParseLimits& limits,
                                                            bool strict_boundaries = false);
/**
 * Writes a package summary to writer.
 *
 * @param writer Destination writer.
 * @param summary Summary to serialize.
 * @param saved_hash_offset Optional output receiving the offset of the
 *        SavedHash field when it is written.
 * @return Empty Status on success, or an argument/encoding error.
 */
Status write_package_summary(BinaryWriter& writer, const PackageSummary& summary,
                             std::uint64_t* saved_hash_offset = nullptr);

/**
 * Validates summary field invariants and ranges against the file size.
 *
 * Structural failures are returned as Error; non-fatal observations are added
 * to diagnostics.
 *
 * @param summary Summary to validate.
 * @param file_size Total package buffer size for range checks.
 * @param limits Parsing limits.
 * @param diagnostics Receives warnings/info.
 * @return Empty Status when valid, or a structural error.
 */
Status validate_package_summary(const PackageSummary& summary, std::uint64_t file_size,
                                const ParseLimits& limits, Diagnostics& diagnostics);

/**
 * Creates a default summary with current supported version constants.
 *
 * @return Default-constructed PackageSummary.
 */
PackageSummary make_default_summary();

} // namespace libuasset
