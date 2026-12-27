// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_SUMMARY_METADATA_H
#define LIBUASSET_ADVANCED_PACKAGE_SUMMARY_METADATA_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Snapshot of package summary metadata returned by uasset_package_get_info.
 *
 * All fields are filled by the library, which also sets struct_size.
 */
typedef struct uasset_package_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Raw package flags stored in the summary. */
    uint32_t package_flags;
    /** Package flags with transient bits masked out. */
    uint32_t effective_package_flags;
    /** Legacy (-9 style) file version value. */
    int32_t legacy_file_version;
    /** Legacy UE3 version value. */
    int32_t legacy_ue3_version;
    /** UE4 object version, or 0 when not present. */
    int32_t file_version_ue4;
    /** UE5 object version, or 0 when not present. */
    int32_t file_version_ue5;
    /** Licensee version. */
    int32_t file_version_licensee;
    /** Number of custom version entries. */
    uint32_t custom_version_count;
    /** Number of name table entries. */
    uint32_t name_count;
    /** Number of import table entries. */
    uint32_t import_count;
    /** Number of export table entries. */
    uint32_t export_count;
    /** Number of per-export dependency lists present in the depends map. */
    uint32_t depends_export_count;
    /** Number of soft package references. */
    uint32_t soft_package_reference_count;
    /** Number of soft object paths. */
    uint32_t soft_object_path_count;
    /** Total serialized header size in bytes. */
    int32_t total_header_size;
    /** File offset of bulk data, or negative when absent. */
    int64_t bulk_data_start_offset;
    /** File offset of the payload TOC, or negative when absent. */
    int64_t payload_toc_offset;
    /**
     * File offset of data resources. Both -1 and 0 are treated as absent for
     * accepted packages; positive values are rejected as cooked.
     */
    int32_t data_resource_offset;
    /** Nonzero when the package carries a SavedHash field. */
    uint32_t has_saved_hash;
    /** Nonzero when the SavedHash was verified during load or validation. */
    uint32_t saved_hash_verified;
    /** Stored 20-byte Blake3 SavedHash digest. */
    uint8_t saved_hash[20];
    /** Nonzero when a package trailer is present. */
    uint8_t has_trailer;
    /** Nonzero when the package uses byte-swapped encoding. */
    uint8_t byte_swapped;
    /** Reserved padding. */
    uint8_t reserved[2];
    /** Number of diagnostics attached to the package. */
    uint32_t diagnostic_count;
} uasset_package_info;

/**
 * Copies summary metadata for a package into out_info.
 */
UASSET_API uasset_status uasset_package_get_info(uasset_package* package,
                                                 uasset_package_info* out_info,
                                                 uasset_error* error);

/**
 * Sets package flags, rejecting unversioned/cooked flags.
 */
UASSET_API uasset_status uasset_package_set_package_flags(uasset_package* package, uint32_t flags,
                                                          uasset_error* error);

/**
 * Raw stored package-summary count and offset fields.
 *
 * Values are copied directly from the parsed summary header without masking,
 * canonicalization or substitution from parsed table sizes. Section counts and
 * offsets use the signed int32 serialized representation, so callers observe
 * the exact stored values (including zero or negative sentinels where a gate
 * permits them). Variable-length summary content (strings, GUIDs, custom
 * versions, generations, engine versions, chunk IDs and additional packages)
 * remains available through the existing package accessors.
 */
typedef struct uasset_package_summary_metadata {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved0;
    /** File offset of the stored 20-byte SavedHash field, or zero when absent. */
    uint64_t saved_hash_offset;
    /** Raw stored NameCount from the summary. */
    int32_t name_count;
    /** Raw stored NameOffset from the summary. */
    int32_t name_offset;
    /** Raw stored SoftObjectPathsCount when serialized, otherwise zero. */
    int32_t soft_object_paths_count;
    /** Raw stored SoftObjectPathsOffset when serialized, otherwise zero. */
    int32_t soft_object_paths_offset;
    /** Raw stored GatherableTextDataCount when serialized, otherwise zero. */
    int32_t gatherable_text_data_count;
    /** Raw stored GatherableTextDataOffset when serialized, otherwise zero. */
    int32_t gatherable_text_data_offset;
    /** Raw stored ExportCount from the summary. */
    int32_t export_count;
    /** Raw stored ExportOffset from the summary. */
    int32_t export_offset;
    /** Raw stored ImportCount from the summary. */
    int32_t import_count;
    /** Raw stored ImportOffset from the summary. */
    int32_t import_offset;
    /** Raw stored MetaDataOffset when serialized, otherwise zero. */
    int32_t metadata_offset;
    /** Raw stored DependsOffset from the summary. */
    int32_t depends_offset;
    /** Raw stored SoftPackageReferencesCount when serialized, otherwise zero. */
    int32_t soft_package_references_count;
    /** Raw stored SoftPackageReferencesOffset when serialized, otherwise zero. */
    int32_t soft_package_references_offset;
    /** Raw stored SearchableNamesOffset when serialized, otherwise zero. */
    int32_t searchable_names_offset;
    /** Raw stored ThumbnailTableOffset from the summary. */
    int32_t thumbnail_table_offset;
    /** Raw stored ImportTypeHierarchiesCount when serialized, otherwise zero. */
    int32_t import_type_hierarchies_count;
    /** Raw stored ImportTypeHierarchiesOffset when serialized, otherwise zero. */
    int32_t import_type_hierarchies_offset;
    /** Raw stored GenerationCount from the summary. */
    int32_t generation_count;
    /** Raw stored AssetRegistryDataOffset from the summary. */
    int32_t asset_registry_data_offset;
    /** Raw stored WorldTileInfoDataOffset when serialized, otherwise zero. */
    int32_t world_tile_info_data_offset;
    /** Raw stored PreloadDependencyOffset when serialized, otherwise zero. */
    int32_t preload_dependency_offset;
    /** Nonzero when LocalizationId is serialized under the stored summary gates. */
    uint8_t has_localization_id;
    /** Reserved padding; zero. */
    uint8_t reserved1[7];
    /** Raw stored TotalHeaderSize from the summary. */
    int32_t total_header_size;
    /** Raw stored BulkDataStartOffset from the summary, negative when absent. */
    int64_t bulk_data_start_offset;
    /** Raw stored PayloadTocOffset from the summary, negative when absent. */
    int64_t payload_toc_offset;
    /** Raw stored DataResourceOffset from the summary, negative when absent. */
    int32_t data_resource_offset;
} uasset_package_summary_metadata;

/**
 * Copies raw stored package-summary count and offset fields.
 *
 * The output is populated from the parsed summary values themselves, never
 * from parsed table counts or canonical rewrite values. This makes stored
 * counts/offsets and gate-dependent field presence observable without changing
 * existing package metadata APIs. Output remains unchanged on failure; error
 * may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param out_metadata Non-NULL destination structure.
 * @param error Optional error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for NULL arguments.
 */
UASSET_API uasset_status uasset_package_get_summary_metadata(
    const uasset_package* package, uasset_package_summary_metadata* out_metadata,
    uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_SUMMARY_METADATA_H */
