#ifndef LIBUASSET_ADVANCED_PACKAGE_SUMMARY_METADATA_H
#define LIBUASSET_ADVANCED_PACKAGE_SUMMARY_METADATA_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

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
typedef struct lu_package_summary_metadata {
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
} lu_package_summary_metadata;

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
 * @return LU_OK, or LU_ERROR_INVALID_ARGUMENT for NULL arguments.
 */
LU_API lu_status lu_package_get_summary_metadata(const lu_package* package,
                                                 lu_package_summary_metadata* out_metadata,
                                                 lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_SUMMARY_METADATA_H */
