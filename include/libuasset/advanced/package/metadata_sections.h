// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_METADATA_SECTIONS_H
#define LIBUASSET_ADVANCED_PACKAGE_METADATA_SECTIONS_H

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Gatherable text entry summary metadata.
 */
typedef struct uasset_gatherable_text_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of source site contexts. */
    uint32_t context_count;
    /** Number of entries in source string localization metadata. */
    uint32_t source_metadata_entry_count;
} uasset_gatherable_text_info;

/**
 * Gatherable text source site context metadata.
 */
typedef struct uasset_gatherable_text_context_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of entries in context info metadata. */
    uint32_t info_metadata_entry_count;
    /** Number of entries in context key metadata. */
    uint32_t key_metadata_entry_count;
    /** Nonzero when the context is editor-only. */
    uint8_t is_editor_only;
    /** Nonzero when the context is optional. */
    uint8_t is_optional;
    /** Nonzero when dev_notes were serialized. */
    uint8_t has_dev_notes;
    /** Reserved padding. */
    uint8_t reserved;
} uasset_gatherable_text_context_info;

/**
 * Legacy offset table row metadata.
 */
typedef struct uasset_offset_table_row_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Four-character chunk type tag. */
    uint8_t fourcc[4];
    /** Reserved 16-bit field stored in the row. */
    uint16_t reserved_field;
    /** Reserved padding. */
    uint16_t reserved_padding;
    /** Row data offset in the package file. */
    uint64_t offset;
    /** Row data size in bytes. */
    uint64_t size;
} uasset_offset_table_row_info;

/**
 * Byte range of one primary or overflow offset-table block.
 */
typedef struct uasset_offset_table_range_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved0;
    /** Start offset of the table block in the package buffer. */
    uint64_t offset;
    /** End offset (exclusive) of the table block in the package buffer. */
    uint64_t end;
} uasset_offset_table_range_info;

/**
 * Location of a localization metadata object tied to a gatherable text entry.
 */
typedef enum uasset_loc_metadata_slot {
    /** Source metadata attached to the gatherable text entry. */
    UASSET_LOC_METADATA_SOURCE = 0,
    /** Site context info metadata attached to a context. */
    UASSET_LOC_METADATA_CONTEXT_INFO = 1,
    /** Site context key metadata attached to a context. */
    UASSET_LOC_METADATA_CONTEXT_KEY = 2
} uasset_loc_metadata_slot;

/**
 * Serialized type discriminator of a localization metadata value.
 */
typedef enum uasset_loc_metadata_kind {
    /** Unknown or invalid metadata type. */
    UASSET_LOC_METADATA_KIND_UNKNOWN = 0,
    /** Boolean metadata value. */
    UASSET_LOC_METADATA_KIND_BOOL = 1,
    /** String metadata value. */
    UASSET_LOC_METADATA_KIND_STRING = 2,
    /** Array of typed metadata values. */
    UASSET_LOC_METADATA_KIND_ARRAY = 3,
    /** Nested object of keyed metadata entries. */
    UASSET_LOC_METADATA_KIND_OBJECT = 4
} uasset_loc_metadata_kind;

/**
 * Localization metadata node summary.
 */
typedef struct uasset_loc_metadata_value_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Serialized metadata type discriminator (uasset_loc_metadata_kind). */
    int32_t type;
    /** Boolean payload when type is boolean. */
    uint8_t bool_value;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Number of object entries when type is object. */
    uint32_t entry_count;
    /** Number of array elements when type is array. */
    uint32_t element_count;
} uasset_loc_metadata_value_info;

/**
 * Asset registry dependency bitset selector.
 */
typedef enum uasset_asset_registry_bitset {
    /** ImportUsedInGame bitset. */
    UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME = 0,
    /** SoftPackageUsedInGame bitset. */
    UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME = 1
} uasset_asset_registry_bitset;

/* Package metadata section queries. */
/**
 * Returns the number of package metadata object entries.
 */
UASSET_API uint32_t uasset_package_metadata_object_count(uasset_package* package);
/**
 * Copies an object metadata key path and tag count.
 *
 * Stored legacy metadata key strings are returned exactly as serialized; no
 * implicit metadata key-remigration table is applied on read.
 */
UASSET_API uasset_status uasset_package_get_metadata_object(uasset_package* package, uint32_t index,
                                                            uasset_string* out_object_path,
                                                            uint32_t* out_tag_count,
                                                            uasset_error* error);
/**
 * Copies the decoded stored key path for one package metadata object.
 *
 * The returned uasset_soft_path_decoded record exposes the stored encoding form:
 * table_index is >= 0 when the metadata key was an indexed soft-object-path
 * table reference and -1 when stored inline; encoding is the resolved
 * UASSET_SOFT_PATH_ENCODING_* form of the inline path or table entry. Stored
 * components are exposed without lossy reformatting: modern package_name and
 * asset_name name references plus sub_path, legacy FName+FString
 * legacy_asset_path plus sub_path, or legacy single-FString full_path.
 * Names refer to the source package's name table. The existing formatted-path
 * getter is unchanged. On success release out_key with
 * uasset_soft_path_decoded_release; out_key remains unchanged on failure. error
 * may be NULL.
 */
UASSET_API uasset_status uasset_package_get_metadata_object_key(uasset_package* package,
                                                                uint32_t index,
                                                                uasset_soft_path_decoded* out_key,
                                                                uasset_error* error);
/**
 * Copies one key/value tag for a package metadata object.
 *
 * Stored key and value strings are preserved unchanged (no remigration).
 */
UASSET_API uasset_status uasset_package_get_metadata_object_tag(
    uasset_package* package, uint32_t object_index, uint32_t tag_index, uasset_string* out_key,
    uasset_string* out_value, uasset_error* error);
/**
 * Returns the number of package metadata root entries.
 */
UASSET_API uint32_t uasset_package_metadata_root_count(uasset_package* package);
/**
 * Copies a package metadata root key/value entry.
 *
 * Stored key and value strings are preserved unchanged (no remigration).
 */
UASSET_API uasset_status uasset_package_get_metadata_root(uasset_package* package, uint32_t index,
                                                          uasset_string* out_key,
                                                          uasset_string* out_value,
                                                          uasset_error* error);

/* Searchable names queries. */
/**
 * Returns the number of searchable-name map entries.
 */
UASSET_API uint32_t uasset_package_searchable_name_entry_count(uasset_package* package);
/**
 * Copies a searchable-name map package index and contained name count.
 */
UASSET_API uasset_status uasset_package_get_searchable_name_entry(uasset_package* package,
                                                                  uint32_t entry_index,
                                                                  int32_t* out_package_index,
                                                                  uint32_t* out_name_count,
                                                                  uasset_error* error);
/**
 * Copies one searchable name from a map entry.
 */
UASSET_API uasset_status uasset_package_get_searchable_name(uasset_package* package,
                                                            uint32_t entry_index,
                                                            uint32_t name_index,
                                                            uasset_string* out_name,
                                                            uasset_error* error);

/* Gatherable text queries. */
/**
 * Returns the number of gatherable text entries.
 */
UASSET_API uint32_t uasset_package_gatherable_text_count(uasset_package* package);
/**
 * Copies a gatherable text entry namespace, source string and metadata counts.
 */
UASSET_API uasset_status uasset_package_get_gatherable_text_entry(
    uasset_package* package, uint32_t index, uasset_gatherable_text_info* out_info,
    uasset_string* out_namespace, uasset_string* out_source_string, uasset_error* error);
/**
 * Copies a gatherable text site context and its metadata counts/flags.
 */
UASSET_API uasset_status uasset_package_get_gatherable_text_context(
    uasset_package* package, uint32_t entry_index, uint32_t context_index,
    uasset_gatherable_text_context_info* out_info, uasset_string* out_key_name,
    uasset_string* out_site_description, uasset_string* out_dev_notes, uasset_error* error);

/* Thumbnail queries. */
/**
 * Returns the number of thumbnail table entries.
 */
UASSET_API uint32_t uasset_package_thumbnail_count(uasset_package* package);
/**
 * Copies thumbnail dimensions, encoding, offsets, object class and path.
 */
UASSET_API uasset_status uasset_package_get_thumbnail(uasset_package* package, uint32_t index,
                                                      uasset_thumbnail_info* out_info,
                                                      uasset_string* out_object_class_name,
                                                      uasset_string* out_object_path,
                                                      uasset_error* error);

/* World tile info queries. */
/**
 * Copies world tile info presence, bounds, layer metadata and parent tile name.
 */
UASSET_API uasset_status uasset_package_get_world_tile_info(
    uasset_package* package, uasset_world_tile_info* out_info, uasset_string* out_layer_name,
    uasset_string* out_parent_tile_package_name, uasset_error* error);
/**
 * Copies one world tile LOD record.
 */
UASSET_API uasset_status uasset_package_get_world_tile_lod(uasset_package* package, uint32_t index,
                                                           uasset_world_tile_lod_info* out_info,
                                                           uasset_error* error);

/* Package trailer queries. */
/**
 * Copies package trailer summary metadata.
 */
UASSET_API uasset_status uasset_package_get_trailer_info(uasset_package* package,
                                                         uasset_trailer_info* out_info,
                                                         uasset_error* error);
/**
 * Copies one package trailer lookup entry and its access-mode label.
 */
UASSET_API uasset_status uasset_package_get_trailer_entry(uasset_package* package, uint32_t index,
                                                          uasset_trailer_entry_info* out_info,
                                                          uasset_string* out_access_mode_name,
                                                          uasset_error* error);

/* Import type hierarchy and offset table queries. */
/**
 * Returns the number of import type hierarchy entries.
 */
UASSET_API uint32_t uasset_package_import_type_hierarchy_count(uasset_package* package);
/**
 * Copies an import type hierarchy package index and supertype count.
 */
UASSET_API uasset_status uasset_package_get_import_type_hierarchy_entry(
    uasset_package* package, uint32_t index, int32_t* out_package_index,
    uint32_t* out_super_type_count, uasset_error* error);
/**
 * Copies one supertype type-resource name set.
 */
UASSET_API uasset_status uasset_package_get_import_type_resource(
    uasset_package* package, uint32_t entry_index, uint32_t resource_index,
    uasset_string* out_type_name, uasset_string* out_package_name, uasset_string* out_class_name,
    uasset_string* out_class_package_name, uasset_error* error);
/**
 * Returns the number of legacy offset table rows.
 */
UASSET_API uint32_t uasset_package_offset_table_row_count(uasset_package* package);
/**
 * Copies one legacy offset table row.
 */
UASSET_API uasset_status uasset_package_get_offset_table_row(uasset_package* package,
                                                             uint32_t index,
                                                             uasset_offset_table_row_info* out_info,
                                                             uasset_error* error);
/**
 * Returns the number of primary/overflow offset-table block ranges.
 */
UASSET_API uint32_t uasset_package_offset_table_range_count(uasset_package* package);
/**
 * Copies one primary/overflow offset-table block range.
 */
UASSET_API uasset_status uasset_package_get_offset_table_range(
    uasset_package* package, uint32_t index, uasset_offset_table_range_info* out_info,
    uasset_error* error);
/**
 * Returns the number of nested offset table offsets.
 */
UASSET_API uint32_t uasset_package_offset_table_nested_offset_count(uasset_package* package);
/**
 * Copies one nested offset table offset.
 */
UASSET_API uasset_status uasset_package_get_offset_table_nested_offset(uasset_package* package,
                                                                       uint32_t index,
                                                                       uint64_t* out_offset,
                                                                       uasset_error* error);

/* Depends map and soft dependency queries. */
/**
 * Returns the number of exports with dependency lists, or 0 for NULL package.
 */
UASSET_API uint32_t uasset_package_depends_export_count(uasset_package* package);
/**
 * Returns the dependency count for an export, or 0 on NULL/invalid input.
 */
UASSET_API uint32_t uasset_package_depends_count(uasset_package* package, uint32_t export_index,
                                                 uasset_error* error);
/**
 * Returns one package index from an export's dependency list.
 */
UASSET_API uasset_status uasset_package_get_depends(uasset_package* package, uint32_t export_index,
                                                    uint32_t dependency_index,
                                                    int32_t* out_package_index,
                                                    uasset_error* error);
/**
 * Returns the soft package reference count, or 0 for NULL package.
 */
UASSET_API uint32_t uasset_package_soft_package_reference_count(uasset_package* package);
/**
 * Copies a soft package reference name.
 */
UASSET_API uasset_status uasset_package_get_soft_package_reference(uasset_package* package,
                                                                   uint32_t index,
                                                                   uasset_name_ref* out_name,
                                                                   uasset_error* error);
/**
 * Returns the soft object path count, or 0 for NULL package.
 */
UASSET_API uint32_t uasset_package_soft_object_path_count(uasset_package* package);
/**
 * Formats a soft object path as a UTF-8 string.
 */
UASSET_API uasset_status uasset_package_get_soft_object_path(uasset_package* package,
                                                             uint32_t index,
                                                             uasset_string* out_path,
                                                             uasset_error* error);

/* Preload dependency queries. */
/**
 * Returns the number of loaded preload dependency indices.
 */
UASSET_API uint32_t uasset_package_preload_dependency_count(uasset_package* package);
/**
 * Copies one preload dependency package index.
 */
UASSET_API uasset_status uasset_package_get_preload_dependency(uasset_package* package,
                                                               uint32_t index,
                                                               int32_t* out_package_index,
                                                               uasset_error* error);

/* Derived export metadata queries. */
/**
 * Extracts derived ParentClass/GeneratedClass metadata from an export stream.
 */
UASSET_API uasset_status uasset_package_get_export_metadata(
    uasset_package* package, uint32_t export_index, uasset_export_metadata* out_metadata,
    uasset_string* out_parent_class, uasset_string* out_generated_class, uasset_error* error);

/* Diagnostic detail queries. */
/**
 * Copies a diagnostic's severity, category, section, offset and message.
 */
UASSET_API uasset_status uasset_package_get_diagnostic_detail(
    uasset_package* package, uint32_t index, uasset_diagnostic_info* out_info,
    uasset_string* out_category, uasset_string* out_section, uasset_string* out_message,
    uasset_error* error);

/* Asset registry dependency bitset queries. */
/**
 * Returns the number of 32-bit storage words in an asset registry bitset.
 *
 * @param package Package handle, or NULL to return 0.
 * @param kind Bitset selector.
 * @return Word count, or 0 for invalid arguments.
 */
UASSET_API uint32_t uasset_package_asset_registry_bitset_word_count(
    uasset_package* package, uasset_asset_registry_bitset kind);
/**
 * Copies one 32-bit storage word from an asset registry bitset.
 *
 * @param package Non-NULL package handle.
 * @param kind Bitset selector.
 * @param word_index Word index within the bitset.
 * @param out_word Non-NULL output receiving the raw word.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_package_get_asset_registry_bitset_word(
    uasset_package* package, uasset_asset_registry_bitset kind, uint32_t word_index,
    uint32_t* out_word, uasset_error* error);

/* Gatherable text localization metadata queries. */
/**
 * Queries a localization metadata node by a path from the metadata object root.
 *
 * An empty path reports the root object summary. Each path component selects
 * an object entry or an array element according to the preceding value type.
 * Source metadata ignores context_index; context slots require a valid context.
 *
 * @param package Non-NULL package handle.
 * @param text_index Gatherable text entry index.
 * @param context_index Context index for context slots.
 * @param slot Metadata object location.
 * @param path Path component array; may be NULL when path_length is 0.
 * @param path_length Number of path components.
 * @param out_info Non-NULL output node summary.
 * @param out_key Non-NULL output receiving the object entry key or empty text.
 * @param out_string Non-NULL output receiving the string payload or empty text.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_package_get_gatherable_text_metadata(
    uasset_package* package, uint32_t text_index, uint32_t context_index,
    uasset_loc_metadata_slot slot, const uint32_t* path, uint32_t path_length,
    uasset_loc_metadata_value_info* out_info, uasset_string* out_key, uasset_string* out_string,
    uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_METADATA_SECTIONS_H */
