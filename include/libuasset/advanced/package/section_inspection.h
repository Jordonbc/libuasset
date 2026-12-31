// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_SECTION_INSPECTION_H
#define LIBUASSET_ADVANCED_PACKAGE_SECTION_INSPECTION_H

#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Optional package tables selectable for read-only selective inspection.
 *
 * The package summary is always inspected. Selecting imports also selects the
 * name table needed to validate import name references. Selecting exports
 * additionally selects imports, names, and the preload dependency array needed
 * to validate export dependency metadata. Selecting package metadata
 * additionally selects names and soft object paths. Selecting soft package
 * references, soft object paths, searchable names, import type hierarchies, or
 * the asset registry additionally selects names for name-reference validation.
 * Preload dependencies, thumbnails, world tile info, the depends map, the
 * legacy offset table, and the package trailer can be selected independently
 * using only summary metadata for locating and package-index validation.
 */
typedef enum uasset_inspection_section_flags {
    /** Serialized name table. */
    UASSET_INSPECTION_NAMES = 0x00000001U,
    /** Serialized import table; requires names as a validation dependency. */
    UASSET_INSPECTION_IMPORTS = 0x00000002U,
    /** Serialized export table; requires imports, names, and preload dependencies. */
    UASSET_INSPECTION_EXPORTS = 0x00000004U,
    /** Serialized per-export depends map. */
    UASSET_INSPECTION_DEPENDS = 0x00000008U,
    /** Flat summary preload dependency package-index array. */
    UASSET_INSPECTION_PRELOAD_DEPENDENCIES = 0x00000010U,
    /** Soft package reference FName list; requires names as a validation dependency. */
    UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES = 0x00000020U,
    /** Serialized soft-object-path table; requires names as a validation dependency. */
    UASSET_INSPECTION_SOFT_OBJECT_PATHS = 0x00000040U,
    /** Serialized searchable-names map; requires names as a validation dependency. */
    UASSET_INSPECTION_SEARCHABLE_NAMES = 0x00000080U,
    /** Serialized import type hierarchy table; requires names as a validation dependency. */
    UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES = 0x00000100U,
    /** Serialized gatherable text section. */
    UASSET_INSPECTION_GATHERABLE_TEXT = 0x00000200U,
    /** Serialized package metadata section; requires names and soft object paths. */
    UASSET_INSPECTION_PACKAGE_METADATA = 0x00000400U,
    /** Serialized world tile info section for supported UE4 layouts. */
    UASSET_INSPECTION_WORLD_TILE_INFO = 0x00000800U,
    /** Serialized object thumbnail table and payloads. */
    UASSET_INSPECTION_THUMBNAILS = 0x00001000U,
    /** Serialized asset registry and dependency data; requires names as a validation dependency. */
    UASSET_INSPECTION_ASSET_REGISTRY = 0x00002000U,
    /** Serialized legacy offset table. */
    UASSET_INSPECTION_OFFSET_TABLE = 0x00004000U,
    /**
     * Serialized package trailer and its preceding ordinary end tag when
     * PayloadTocOffset locates a trailer.
     */
    UASSET_INSPECTION_TRAILER = 0x00008000U,
    /** All optional tables. */
    UASSET_INSPECTION_ALL = 0x0000FFFFU
} uasset_inspection_section_flags;

/**
 * Immutable opaque handle for a bounded selective package inspection.
 *
 * The handle owns only decoded summary and selected-table snapshot data and
 * does not retain the input buffer, file descriptor, or mapping after open
 * returns. It never exposes a mutable or writable package and never verifies
 * the package SavedHash (because that would require reading unselected body
 * bytes). Unselected tables, export payload bodies, the ordinary end tag, and
 * the package trailer are not validated unless selected; selecting thumbnails
 * reads their encoded payload bodies, and selecting the trailer validates the
 * located trailer including local compressed-buffer headers and its preceding
 * ordinary end tag. Independent handles and shared const queries are
 * thread-safe; release requires caller synchronization.
 */
typedef struct uasset_package_inspection uasset_package_inspection;

/**
 * Summary metadata always produced by selective package inspection.
 */
typedef struct uasset_package_inspection_summary {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Caller-requested uasset_inspection_section_flags bits. */
    uint32_t requested_sections;
    /** Effective table bits loaded, including validation dependencies. */
    uint32_t loaded_sections;
    /** Total inspected input byte count. */
    uint64_t file_size;
    /** End offset of the parsed summary in the input buffer. */
    uint64_t summary_end_offset;
    /** Serialized package flags. */
    uint32_t package_flags;
    /** Package flags with transient bits masked out. */
    uint32_t effective_package_flags;
    /** Unpacked legacy file version. */
    int32_t legacy_file_version;
    /** Legacy UE3 version when serialized. */
    int32_t legacy_ue3_version;
    /** UE4 object version. */
    int32_t file_version_ue4;
    /** UE5 object version. */
    int32_t file_version_ue5;
    /** Licensee version. */
    int32_t file_version_licensee;
    /** Number of custom version entries. */
    uint32_t custom_version_count;
    /** Serialized name table count from the summary. */
    uint32_t name_count;
    /** Serialized import table count from the summary. */
    uint32_t import_count;
    /** Serialized export table count from the summary. */
    uint32_t export_count;
    /** Serialized soft package reference count from the summary. */
    uint32_t soft_package_reference_count;
    /** Serialized soft object path count from the summary. */
    uint32_t soft_object_path_count;
    /** Serialized import type hierarchy count from the summary. */
    uint32_t import_type_hierarchy_count;
    /** Serialized gatherable text count from the summary. */
    uint32_t gatherable_text_count;
    /** Serialized preload dependency count from the summary (-1 or 0 when absent). */
    int32_t preload_dependency_count;
    /** Total serialized header size in bytes. */
    int32_t total_header_size;
    /** File offset of bulk data, or negative when absent. */
    int64_t bulk_data_start_offset;
    /** File offset of the payload TOC, or negative when absent. */
    int64_t payload_toc_offset;
    /** Cooked data-resource offset sentinel/field from the summary. */
    int32_t data_resource_offset;
    /** Nonzero when the summary carries a SavedHash field. */
    uint32_t has_saved_hash;
    /** Nonzero when a depends map offset is present in the summary. */
    uint8_t has_depends_map;
    /** Nonzero when a package metadata offset is present in the summary. */
    uint8_t has_package_metadata;
    /** Nonzero when a thumbnail table offset is present in the summary. */
    uint8_t has_thumbnail_table;
    /** Nonzero when an asset registry data offset is present in the summary. */
    uint8_t has_asset_registry_data;
    /** Nonzero when a world tile info data offset is present in the summary. */
    uint8_t has_world_tile_info;
    /** Nonzero when a packed offset-table location is present in the summary. */
    uint8_t has_offset_table;
    /** Nonzero when a PayloadTocOffset locates a package trailer. */
    uint8_t has_trailer;
    /** Nonzero when the summary uses byte-swapped encoding. */
    uint8_t byte_swapped;
    /** Stored 20-byte Blake3 SavedHash digest. */
    uint8_t saved_hash[20];
    /** Number of diagnostics recorded while parsing selected sections. */
    uint32_t diagnostic_count;
} uasset_package_inspection_summary;

/**
 * Opens a read-only selective inspection over in-memory package bytes.
 *
 * The summary is always parsed and validated using the supplied or default
 * parsing limits. Only requested tables and their validation dependencies are
 * read and parsed; unselected section bodies are not read. Malformed unselected
 * table bodies do not cause failure; malformed selected tables fail with a
 * structured error. Selecting thumbnails reads their encoded payload bodies.
 * Selecting the trailer validates the located trailer header/entries/footer,
 * local compressed-buffer headers, and the ordinary end tag immediately
 * preceding it; it does not verify SavedHash or validate unselected sections
 * or payload bodies. The input buffer is not retained after the call returns.
 *
 * @param data Input package bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param section_flags Bitwise OR of uasset_inspection_section_flags values.
 * @param limits Optional parsing limits; NULL uses defaults.
 * @param error Optional structured error output.
 * @return New inspection handle, or NULL on failure.
 */
UASSET_API uasset_package_inspection*
uasset_package_inspection_open_memory(const uint8_t* data, size_t size, uint32_t section_flags,
                                      const uasset_parse_limits* limits, uasset_error* error);

/**
 * Opens a read-only selective inspection over a package file using positioned reads.
 *
 * Semantics match uasset_package_inspection_open_memory, with section_flags 0
 * selecting the summary only. The file descriptor is closed before the call
 * returns; the input file may be removed or replaced after success. Positioned
 * reads are recommended when the file may be truncated concurrently.
 *
 * @param path_utf8 Non-empty UTF-8 path to a package file.
 * @param section_flags Bitwise OR of uasset_inspection_section_flags values.
 * @param limits Optional parsing limits; NULL uses defaults.
 * @param error Optional structured error output.
 * @return New inspection handle, or NULL on failure.
 */
UASSET_API uasset_package_inspection*
uasset_package_inspection_open_file(const char* path_utf8, uint32_t section_flags,
                                    const uasset_parse_limits* limits, uasset_error* error);

/**
 * Opens a read-only selective inspection over a memory-mapped package file.
 *
 * Semantics match uasset_package_inspection_open_file. The mapping is released
 * before the call returns and is not retained by the handle. Mapping faults if
 * the file is truncated concurrently; use positioned open when that is possible.
 *
 * @param path_utf8 Non-empty UTF-8 path to a package file.
 * @param section_flags Bitwise OR of uasset_inspection_section_flags values.
 * @param limits Optional parsing limits; NULL uses defaults.
 * @param error Optional structured error output.
 * @return New inspection handle, or NULL on failure.
 */
UASSET_API uasset_package_inspection*
uasset_package_inspection_open_file_mapped(const char* path_utf8, uint32_t section_flags,
                                           const uasset_parse_limits* limits, uasset_error* error);

/**
 * Releases a selective inspection handle; NULL is ignored.
 */
UASSET_API void uasset_package_inspection_release(uasset_package_inspection* inspection);

/**
 * Copies the summary snapshot from a selective inspection.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out_summary Non-NULL output structure overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_package_inspection_get_summary(
    const uasset_package_inspection* inspection, uasset_package_inspection_summary* out_summary,
    uasset_error* error);

/**
 * Copies the package name from the parsed summary as UTF-8.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out_name Non-NULL output string released with uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_INTERNAL.
 */
UASSET_API uasset_status uasset_package_inspection_get_package_name(
    const uasset_package_inspection* inspection, uasset_string* out_name, uasset_error* error);

/**
 * Returns the number of decoded name entries, or 0 when not loaded.
 */
UASSET_API uint32_t
uasset_package_inspection_name_count(const uasset_package_inspection* inspection);

/**
 * Copies one decoded name table entry as UTF-8.
 *
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid handle/unloaded table/
 *         index, or UASSET_ERROR_INTERNAL on allocation failure.
 */
UASSET_API uasset_status
uasset_package_inspection_get_name(const uasset_package_inspection* inspection, uint32_t name_index,
                                   uasset_string* out_name, uasset_error* error);

/**
 * Returns the number of decoded import entries, or 0 when not loaded.
 */
UASSET_API uint32_t
uasset_package_inspection_import_count(const uasset_package_inspection* inspection);

/**
 * Copies one decoded import table entry.
 *
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid handle/unloaded table/
 *         index, or UASSET_ERROR_INTERNAL on allocation failure.
 */
UASSET_API uasset_status uasset_package_inspection_get_import(
    const uasset_package_inspection* inspection, uint32_t import_index,
    uasset_import_info* out_info, uasset_error* error);

/**
 * Returns the number of decoded export entries, or 0 when not loaded.
 */
UASSET_API uint32_t
uasset_package_inspection_export_count(const uasset_package_inspection* inspection);

/**
 * Copies one decoded export table entry, including preload dependency fields.
 *
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid handle/unloaded table/
 *         index, or UASSET_ERROR_INTERNAL on allocation failure.
 */
UASSET_API uasset_status uasset_package_inspection_get_export(
    const uasset_package_inspection* inspection, uint32_t export_index,
    uasset_export_info* out_info, uasset_error* error);

/**
 * Returns the number of decoded per-export dependency lists, or 0 when not loaded.
 */
UASSET_API uint32_t
uasset_package_inspection_depends_export_count(const uasset_package_inspection* inspection);

/**
 * Returns the dependency count for one decoded export list.
 *
 * Writes an error and returns 0 when the depends map is not loaded or the
 * export index is out of range.
 */
UASSET_API uint32_t uasset_package_inspection_depends_count(
    const uasset_package_inspection* inspection, uint32_t export_index, uasset_error* error);

/**
 * Copies one raw package-index dependency from the decoded depends map.
 *
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for invalid handle/unloaded map/
 *         index.
 */
UASSET_API uasset_status uasset_package_inspection_get_depends(
    const uasset_package_inspection* inspection, uint32_t export_index, uint32_t dependency_index,
    int32_t* out_package_index, uasset_error* error);

/**
 * Returns the number of decoded preload dependency package indices, or 0 when
 * the preload dependency table was not loaded.
 */
UASSET_API uint32_t
uasset_package_inspection_preload_dependency_count(const uasset_package_inspection* inspection);

/**
 * Copies one package index from the decoded preload dependency array.
 *
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for invalid handle/unloaded table/
 *         index.
 */
UASSET_API uasset_status uasset_package_inspection_get_preload_dependency(
    const uasset_package_inspection* inspection, uint32_t dependency_index,
    int32_t* out_package_index, uasset_error* error);

/**
 * Returns the number of decoded soft package references, or 0 when the soft
 * package reference table was not loaded.
 */
UASSET_API uint32_t
uasset_package_inspection_soft_package_reference_count(const uasset_package_inspection* inspection);

/**
 * Copies one decoded soft package reference name.
 *
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for invalid handle/unloaded table/
 *         index.
 */
UASSET_API uasset_status uasset_package_inspection_get_soft_package_reference(
    const uasset_package_inspection* inspection, uint32_t reference_index,
    uasset_name_ref* out_name, uasset_error* error);

/** Serialized soft-object-path variant. */
typedef enum uasset_inspection_soft_path_variant {
    /** Modern package/asset FName pair plus UTF-8 sub-path. */
    UASSET_INSPECTION_SOFT_PATH_MODERN_DIRECT = 1,
    /** Legacy asset-path FName plus FString sub-path. */
    UASSET_INSPECTION_SOFT_PATH_LEGACY_FNAME_FSTRING = 2,
    /** Legacy full-path FString only. */
    UASSET_INSPECTION_SOFT_PATH_LEGACY_FSTRING_ONLY = 3
} uasset_inspection_soft_path_variant;

/** Decoded soft-object-path identity and variant metadata. */
typedef struct uasset_inspection_soft_object_path_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_inspection_soft_path_variant value. */
    uint32_t variant;
    /** Package name FName for the modern direct variant. */
    uasset_name_ref package_name;
    /** Asset name FName for the modern direct variant. */
    uasset_name_ref asset_name;
    /** Asset path FName for the legacy FName/FString variant. */
    uasset_name_ref legacy_asset_path;
    /** Nonzero when the modern path carries preserved legacy sub-path wire bytes. */
    uint8_t has_legacy_raw_sub_path_wire;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_inspection_soft_object_path_info;

/** Returns the number of decoded soft object paths, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_soft_object_path_count(const uasset_package_inspection* inspection);

/**
 * Copies one decoded soft object path.
 *
 * The three string outputs are always required and receive UTF-8 text for the
 * selected variant; inactive variant strings are empty. Outputs are unchanged
 * on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_soft_object_path(
    const uasset_package_inspection* inspection, uint32_t path_index,
    uasset_inspection_soft_object_path_info* out_info, uasset_string* out_sub_path,
    uasset_string* out_legacy_sub_path, uasset_string* out_legacy_full_path, uasset_error* error);

/** Returns the number of decoded searchable-name map entries, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_searchable_name_entry_count(const uasset_package_inspection* inspection);

/** Copies one searchable-name map package index and contained name count. */
UASSET_API uasset_status uasset_package_inspection_get_searchable_name_entry(
    const uasset_package_inspection* inspection, uint32_t entry_index, int32_t* out_package_index,
    uint32_t* out_name_count, uasset_error* error);

/** Copies one resolved searchable name from a searchable-name map entry. */
UASSET_API uasset_status uasset_package_inspection_get_searchable_name(
    const uasset_package_inspection* inspection, uint32_t entry_index, uint32_t name_index,
    uasset_string* out_name, uasset_error* error);

/** Returns the number of decoded import type hierarchy entries, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_import_type_hierarchy_count(const uasset_package_inspection* inspection);

/** Copies one import type hierarchy entry package index and supertype count. */
UASSET_API uasset_status uasset_package_inspection_get_import_type_hierarchy_entry(
    const uasset_package_inspection* inspection, uint32_t entry_index, int32_t* out_package_index,
    uint32_t* out_super_type_count, uasset_error* error);

/** Decoded import type resource name references. */
typedef struct uasset_inspection_import_type_resource_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Type name reference. */
    uasset_name_ref type_name;
    /** Package name reference. */
    uasset_name_ref package_name;
    /** Class name reference. */
    uasset_name_ref class_name;
    /** Class package name reference. */
    uasset_name_ref class_package_name;
} uasset_inspection_import_type_resource_info;

/**
 * Copies one import type hierarchy supertype resource and its resolved UTF-8
 * name strings. All output pointers are required and unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_import_type_resource(
    const uasset_package_inspection* inspection, uint32_t entry_index, uint32_t resource_index,
    uasset_inspection_import_type_resource_info* out_info, uasset_string* out_type_name,
    uasset_string* out_package_name, uasset_string* out_class_name,
    uasset_string* out_class_package_name, uasset_error* error);

/** Returns the number of decoded gatherable text entries, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_gatherable_text_count(const uasset_package_inspection* inspection);

/** Copies one gatherable text entry summary and its namespace/source strings. */
UASSET_API uasset_status uasset_package_inspection_get_gatherable_text(
    const uasset_package_inspection* inspection, uint32_t entry_index,
    uasset_gatherable_text_info* out_info, uasset_string* out_namespace,
    uasset_string* out_source_string, uasset_error* error);

/** Copies one gatherable text site context summary and its text fields. */
UASSET_API uasset_status uasset_package_inspection_get_gatherable_text_context(
    const uasset_package_inspection* inspection, uint32_t entry_index, uint32_t context_index,
    uasset_gatherable_text_context_info* out_info, uasset_string* out_key_name,
    uasset_string* out_site_description, uasset_string* out_dev_notes, uasset_error* error);

/** Returns the number of decoded package metadata object entries, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_metadata_object_count(const uasset_package_inspection* inspection);

/**
 * Copies one package metadata object path (formatted from the decoded soft
 * object path) and its tag count.
 */
UASSET_API uasset_status uasset_package_inspection_get_metadata_object(
    const uasset_package_inspection* inspection, uint32_t object_index,
    uasset_string* out_object_path, uint32_t* out_tag_count, uasset_error* error);

/** Copies one key/value tag of a package metadata object entry. */
UASSET_API uasset_status uasset_package_inspection_get_metadata_object_tag(
    const uasset_package_inspection* inspection, uint32_t object_index, uint32_t tag_index,
    uasset_string* out_key, uasset_string* out_value, uasset_error* error);

/** Returns the number of decoded package metadata root entries, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_metadata_root_count(const uasset_package_inspection* inspection);

/** Copies one package metadata root key/value entry. */
UASSET_API uasset_status uasset_package_inspection_get_metadata_root(
    const uasset_package_inspection* inspection, uint32_t root_index, uasset_string* out_key,
    uasset_string* out_value, uasset_error* error);

/** Returns the number of decoded thumbnail entries, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_thumbnail_count(const uasset_package_inspection* inspection);

/**
 * Copies one thumbnail entry summary, object class name and object path.
 *
 * Outputs are unchanged on error; all output pointers are required.
 */
UASSET_API uasset_status uasset_package_inspection_get_thumbnail(
    const uasset_package_inspection* inspection, uint32_t index, uasset_thumbnail_info* out_info,
    uasset_string* out_object_class_name, uasset_string* out_object_path, uasset_error* error);

/**
 * Copies decoded world tile info metadata, layer name and parent tile name.
 *
 * The section must be loaded; when it was loaded but absent, out_info reports
 * present as zero and both output strings are empty. Outputs are unchanged on
 * error.
 */
UASSET_API uasset_status uasset_package_inspection_world_tile_info(
    const uasset_package_inspection* inspection, uasset_world_tile_info* out_info,
    uasset_string* out_layer_name, uasset_string* out_parent_tile_package_name,
    uasset_error* error);

/** Returns the number of decoded world tile LOD records, or 0 when unavailable. */
UASSET_API uint32_t
uasset_package_inspection_world_tile_lod_count(const uasset_package_inspection* inspection);

/**
 * Copies one world tile LOD record. The output is unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_world_tile_lod(
    const uasset_package_inspection* inspection, uint32_t index,
    uasset_world_tile_lod_info* out_info, uasset_error* error);

/** Returns the number of decoded asset registry objects, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_asset_registry_object_count(const uasset_package_inspection* inspection);

/**
 * Copies one asset registry object path, class name and tag count.
 *
 * Outputs are unchanged on error; all output pointers are required.
 */
UASSET_API uasset_status uasset_package_inspection_get_asset_registry_object(
    const uasset_package_inspection* inspection, uint32_t index, uasset_string* out_object_path,
    uasset_string* out_class_name, uint32_t* out_tag_count, uasset_error* error);

/**
 * Copies one key/value tag for an asset registry object.
 *
 * Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_asset_registry_tag(
    const uasset_package_inspection* inspection, uint32_t object_index, uint32_t tag_index,
    uasset_string* out_key, uasset_string* out_value, uasset_error* error);

/** Returns the number of 32-bit storage words in a loaded asset registry bitset. */
UASSET_API uint32_t uasset_package_inspection_asset_registry_bitset_word_count(
    const uasset_package_inspection* inspection, uasset_asset_registry_bitset kind);

/**
 * Copies one raw asset registry bitset word.
 *
 * The section must be loaded; the output is unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_asset_registry_bitset_word(
    const uasset_package_inspection* inspection, uasset_asset_registry_bitset kind,
    uint32_t word_index, uint32_t* out_word, uasset_error* error);

/** Returns the number of decoded extra package dependency records, or 0 when not loaded. */
UASSET_API uint32_t uasset_package_inspection_asset_registry_extra_dependency_count(
    const uasset_package_inspection* inspection);

/**
 * Copies one extra package dependency name reference and flags mask.
 *
 * Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_asset_registry_extra_dependency(
    const uasset_package_inspection* inspection, uint32_t index, uasset_name_ref* out_name,
    uint32_t* out_flags, uasset_error* error);

/** Returns the number of decoded legacy offset-table rows, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_offset_table_row_count(const uasset_package_inspection* inspection);

/**
 * Copies one decoded legacy offset-table row.
 *
 * Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_offset_table_row(
    const uasset_package_inspection* inspection, uint32_t index,
    uasset_offset_table_row_info* out_info, uasset_error* error);

/** Returns the number of decoded offset-table block ranges, or 0 when not loaded. */
UASSET_API uint32_t
uasset_package_inspection_offset_table_range_count(const uasset_package_inspection* inspection);

/**
 * Copies one decoded offset-table block range. The output is unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_offset_table_range(
    const uasset_package_inspection* inspection, uint32_t index,
    uasset_offset_table_range_info* out_info, uasset_error* error);

/** Returns the number of decoded offset-table block offsets, or 0 when not loaded. */
UASSET_API uint32_t uasset_package_inspection_offset_table_nested_offset_count(
    const uasset_package_inspection* inspection);

/**
 * Copies one decoded offset-table block offset. The output is unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_offset_table_nested_offset(
    const uasset_package_inspection* inspection, uint32_t index, uint64_t* out_offset,
    uasset_error* error);

/**
 * Copies decoded package trailer summary metadata.
 *
 * When the trailer section was loaded but no trailer is located, present is
 * zero and the remaining fields are zero. Outputs are unchanged on error.
 */
UASSET_API uasset_status
uasset_package_inspection_trailer_info(const uasset_package_inspection* inspection,
                                       uasset_trailer_info* out_info, uasset_error* error);

/** Returns the number of decoded trailer lookup entries, or 0 when unavailable. */
UASSET_API uint32_t
uasset_package_inspection_trailer_entry_count(const uasset_package_inspection* inspection);

/**
 * Copies one decoded trailer lookup entry and its access-mode label.
 *
 * Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_package_inspection_get_trailer_entry(
    const uasset_package_inspection* inspection, uint32_t index,
    uasset_trailer_entry_info* out_info, uasset_string* out_access_mode_name, uasset_error* error);

/** Resolution state for an inspected object identity field. */
typedef enum uasset_inspection_identity_state {
    /** Identity resolved from package data. */
    UASSET_INSPECTION_IDENTITY_RESOLVED = 0,
    /** Identity known absent by package layout. */
    UASSET_INSPECTION_IDENTITY_ABSENT = 1,
    /** Identity unavailable because required data was not loaded or supported. */
    UASSET_INSPECTION_IDENTITY_UNAVAILABLE = 2,
    /** Identity present but could not be resolved. */
    UASSET_INSPECTION_IDENTITY_UNRESOLVED = 3
} uasset_inspection_identity_state;

/** Per-object identity resolution report for inspected metadata. */
typedef struct uasset_inspection_object_resolution {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_inspection_identity_state for the object path. */
    uint32_t object_path_state;
    /** uasset_inspection_identity_state for the class path. */
    uint32_t class_path_state;
    /** Resolved class name text, empty when unavailable. */
    uasset_string class_name;
} uasset_inspection_object_resolution;

/**
 * Extracts semantic metadata for one selected import or export object.
 *
 * The primary IMPORTS or EXPORTS section must be loaded; otherwise returns
 * UASSET_ERROR_UNSUPPORTED_OPERATION with error section
 * "inspection-section-unavailable". Each identity field reports RESOLVED,
 * ABSENT, UNAVAILABLE, or UNRESOLVED. Malformed outer or class chains return
 * UASSET_ERROR_MALFORMED_STRUCTURE. ClassIndex 0 reports the known class name
 * "Class"; qualified "/Script/CoreUObject.Class" is emitted only when
 * stored/serialized identity establishes it without the caller hint. The hint
 * is ignored for that qualification and cannot upgrade a nameless zero-class
 * export. A root import whose unnumbered ObjectName is None remains an
 * unresolved placeholder even when PackageName is present and yields no
 * Package.None path. For nonzero class targets, class_path is emitted only
 * when class_path_state is RESOLVED; otherwise it is empty. Imported and local
 * class identities resolve from loaded tables. The legacy simple
 * uasset_package_get_object_metadata projection is unchanged and retains
 * relative class paths for nameless local class targets and an empty
 * zero-class path. Serialized import package identity takes priority;
 * otherwise package_path_hint_utf8 overrides the summary package name
 * fallback. No export payload is read and no identity is inferred from a file
 * name. Outputs are unchanged on error; the resolution class_name string must
 * be released with uasset_string_release.
 *
 * @param inspection Non-NULL inspection handle.
 * @param kind Object table kind (imports or exports).
 * @param index Object index within the selected table.
 * @param package_path_hint_utf8 Optional UTF-8 package path fallback; NULL or
 *        empty means no hint.
 * @param out_metadata Non-NULL output metadata structure.
 * @param out_resolution Non-NULL output resolution report.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION, UASSET_ERROR_MALFORMED_STRUCTURE,
 *         or UASSET_ERROR_INTERNAL.
 */
UASSET_API uasset_status uasset_package_inspection_get_object_metadata(
    const uasset_package_inspection* inspection, uasset_object_kind kind, uint32_t index,
    const char* package_path_hint_utf8, uasset_object_metadata* out_metadata,
    uasset_inspection_object_resolution* out_resolution, uasset_error* error);

/**
 * Scope report for one inspection dependency read request.
 *
 * The three source fields are bitmasks of dependency source section flags, not
 * counts. requested_sources is source_flags. present_sources is the requested
 * subset that is both layout-supported and present: imports (ImportCount > 0
 * or ImportOffset != 0), depends (DependsOffset != 0), preload
 * (PreloadDependencyCount > 0; -1 sentinel absent), soft package references
 * (count > 0 or offset != 0), soft object paths (count > 0 or offset != 0),
 * and asset registry (AssetRegistryDataOffset != 0; when the registry section
 * is loaded, both the main registry record and dependency subrecord must be
 * present). not_in_layout_sources is the requested subset excluded by
 * historical version gates for the source: preload UE4 < 507, soft package
 * references UE4 < 384, soft object paths UE5 < 1008, and a present registry
 * main record under FilterEditorOnly or UE4 below the dependency-flags gate.
 * Empty present sections with a nonzero summary descriptor count as present;
 * absent descriptors and version-gated sources are not present; fully absent
 * registry main records are proven absent rather than version-excluded.
 */
typedef struct uasset_inspection_dependency_scope {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Bitmask of requested dependency source section flags. */
    uint32_t requested_sources;
    /** Bitmask of requested sources present in the package layout. */
    uint32_t present_sources;
    /** Bitmask of requested sources excluded by historical version gates. */
    uint32_t not_in_layout_sources;
} uasset_inspection_dependency_scope;

/** Source of one inspected dependency record. */
typedef enum uasset_dependency_record_source {
    /** Import object package contribution. */
    UASSET_DEPENDENCY_RECORD_IMPORT_OBJECT = 1,
    /** Import class package contribution. */
    UASSET_DEPENDENCY_RECORD_IMPORT_CLASS = 2,
    /** Per-export depends-map entry. */
    UASSET_DEPENDENCY_RECORD_DEPENDS = 3,
    /** Per-export preload dependency edge. */
    UASSET_DEPENDENCY_RECORD_PRELOAD = 4,
    /** Soft package reference declaration. */
    UASSET_DEPENDENCY_RECORD_SOFT_PACKAGE = 5,
    /** Soft object path package component. */
    UASSET_DEPENDENCY_RECORD_SOFT_OBJECT_PATH = 6,
    /** Asset registry import-used dependency. */
    UASSET_DEPENDENCY_RECORD_REGISTRY_IMPORT = 7,
    /** Asset registry soft-package-used dependency. */
    UASSET_DEPENDENCY_RECORD_REGISTRY_SOFT_PACKAGE = 8,
    /** Asset registry extra package dependency. */
    UASSET_DEPENDENCY_RECORD_REGISTRY_EXTRA = 9
} uasset_dependency_record_source;

/**
 * Decoded provenance information for one dependency record.
 *
 * source_index addresses the source table/list (import index, owning export
 * index, soft reference index, soft path index, asset registry import index,
 * registry soft reference index, or extra dependency index).
 * target_package_index is the raw package index for DEPENDS/PRELOAD records
 * (negative import, positive local export, zero null), the negative import
 * package index for IMPORT_OBJECT and REGISTRY_IMPORT records, and 0 for
 * records that are not package-index addressed. Unresolved target package and
 * object path strings are empty. Records are never deduplicated; aggregate
 * class lists retain first-spelling case-folded dedup and self exclusion.
 */
typedef struct uasset_dependency_record_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_dependency_record_source value. */
    uint32_t source;
    /** Source table/export/object index for the record. */
    uint32_t source_index;
    /** Target package index, or 0 when not package-index addressed. */
    int32_t target_package_index;
    /** Preload dependency category, or 0 when not a preload record. */
    uint32_t preload_category;
    /** Asset registry extra dependency flags, or 0 otherwise. */
    uint32_t registry_extra_flags;
} uasset_dependency_record_info;

/**
 * Reads dependency records from selected inspection tables into an owned snapshot.
 *
 * source_flags must be a nonzero subset of UASSET_INSPECTION_IMPORTS,
 * UASSET_INSPECTION_DEPENDS, UASSET_INSPECTION_PRELOAD_DEPENDENCIES,
 * UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES, UASSET_INSPECTION_SOFT_OBJECT_PATHS,
 * and UASSET_INSPECTION_ASSET_REGISTRY. Selection is explicit: loading more
 * sections never adds sources. Requested sources absent from the summary/layout
 * or excluded by historical version gates contribute no rows; a requested
 * source that is present in layout but whose section was not loaded, or whose
 * required prerequisite is missing, fails with
 * UASSET_ERROR_UNSUPPORTED_OPERATION and section
 * "inspection-section-unavailable" without publishing outputs.
 *
 * Prerequisites: imports need the import table and names; depends needs the
 * depends map and, when any raw negative target exists, imports and names
 * (positive local edges are valid without exports); nonempty preload needs
 * exports and names and, when negative targets exist, imports; soft package
 * references and paths need names; asset registry needs the loaded registry
 * section with dependency subrecord and names, plus imports when import-used
 * bits are set or soft references when soft-package-used bits are set;
 * registry extras need names only. Records are ordered by source kind 1..9
 * then serialized/source order and are never deduplicated. Per source:
 * IMPORT_OBJECT/IMPORT_CLASS use import index as source_index and the negative
 * import package index/0 as target_package_index; DEPENDS uses owning export
 * index, raw target index, and an import or local export object path when
 * fully qualified; PRELOAD uses owning export index, raw target index,
 * category 1..4; SOFT_PACKAGE uses reference index with target index 0;
 * SOFT_OBJECT_PATH uses path index, target index 0, extracted package and
 * formatted full path; REGISTRY_IMPORT uses import index, negative import
 * target index, resolved package/object path; REGISTRY_SOFT_PACKAGE uses
 * reference index with target index 0; REGISTRY_EXTRA uses entry index, target
 * index 0, and raw flags. The snapshot is immutable, independent of the
 * inspection handle, and has no external target existence resolution or
 * reverse dependencies. *out_snapshot must be NULL on entry; on failure
 * out_snapshot and out_scope are unchanged. Aggregate class lists and simple
 * hard/soft dependency categories are populated from the same selection; simple
 * full-package snapshots report zero records.
 *
 * @param inspection Non-NULL inspection handle.
 * @param source_flags Nonzero bitmask subset of the six dependency source
 *        section flags.
 * @param out_snapshot Non-NULL pointer to a NULL snapshot pointer output.
 * @param out_scope Non-NULL scope report output.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION, UASSET_ERROR_MALFORMED_STRUCTURE,
 *         or UASSET_ERROR_INTERNAL.
 */
UASSET_API uasset_status uasset_package_inspection_read_dependencies(
    const uasset_package_inspection* inspection, uint32_t source_flags,
    uasset_dependency_snapshot** out_snapshot, uasset_inspection_dependency_scope* out_scope,
    uasset_error* error);

/**
 * Returns the number of package names in one dependency class.
 *
 * @param snapshot Snapshot handle; NULL returns 0.
 * @param dependency_class Dependency class to query; invalid values return 0.
 * @return Number of package names in the class.
 */
UASSET_API uint32_t uasset_dependency_snapshot_class_count(
    const uasset_dependency_snapshot* snapshot, uasset_dependency_class dependency_class);

/**
 * Copies one dependency class package name as UTF-8.
 *
 * Outputs are unchanged on error.
 *
 * @param snapshot Non-NULL snapshot handle.
 * @param dependency_class Valid dependency class.
 * @param index Index within the selected class list.
 * @param out_package_name Non-NULL output string released with
 *        uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_INTERNAL.
 */
UASSET_API uasset_status uasset_dependency_snapshot_get_class(
    const uasset_dependency_snapshot* snapshot, uasset_dependency_class dependency_class,
    uint32_t index, uasset_string* out_package_name, uasset_error* error);

/**
 * Returns the number of decoded dependency records in the snapshot.
 *
 * Simple uasset_package_read_dependencies snapshots populate class lists and
 * hard/soft categories only and report zero records; inspection snapshots
 * report selected provenance rows including duplicates.
 *
 * @param snapshot Snapshot handle; NULL returns 0.
 * @return Number of decoded dependency records.
 */
UASSET_API uint32_t
uasset_dependency_snapshot_record_count(const uasset_dependency_snapshot* snapshot);

/**
 * Copies one dependency record and its resolved target names as UTF-8.
 *
 * Outputs are unchanged on error. Simple full-package snapshots report zero
 * records, so every index is out of range.
 *
 * @param snapshot Non-NULL snapshot handle.
 * @param index Record index within the snapshot.
 * @param out_info Non-NULL output record info structure.
 * @param out_target_package Non-NULL output package string released with
 *        uasset_string_release; empty when unresolved.
 * @param out_target_object_path Non-NULL output object path string released
 *        with uasset_string_release; empty when unresolved.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_INTERNAL.
 */
UASSET_API uasset_status uasset_dependency_snapshot_get_record(
    const uasset_dependency_snapshot* snapshot, uint32_t index,
    uasset_dependency_record_info* out_info, uasset_string* out_target_package,
    uasset_string* out_target_object_path, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_SECTION_INSPECTION_H */
