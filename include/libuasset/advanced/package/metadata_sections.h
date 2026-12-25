#ifndef LIBUASSET_ADVANCED_PACKAGE_METADATA_SECTIONS_H
#define LIBUASSET_ADVANCED_PACKAGE_METADATA_SECTIONS_H

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/libuasset.h>

typedef struct lu_soft_path_decoded lu_soft_path_decoded;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Gatherable text entry summary metadata.
 */
typedef struct lu_gatherable_text_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of source site contexts. */
    uint32_t context_count;
    /** Number of entries in source string localization metadata. */
    uint32_t source_metadata_entry_count;
} lu_gatherable_text_info;

/**
 * Gatherable text source site context metadata.
 */
typedef struct lu_gatherable_text_context_info {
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
} lu_gatherable_text_context_info;

/**
 * Legacy offset table row metadata.
 */
typedef struct lu_offset_table_row_info {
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
} lu_offset_table_row_info;

/**
 * Byte range of one primary or overflow offset-table block.
 */
typedef struct lu_offset_table_range_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved0;
    /** Start offset of the table block in the package buffer. */
    uint64_t offset;
    /** End offset (exclusive) of the table block in the package buffer. */
    uint64_t end;
} lu_offset_table_range_info;

/**
 * Location of a localization metadata object tied to a gatherable text entry.
 */
typedef enum lu_loc_metadata_slot {
    /** Source metadata attached to the gatherable text entry. */
    LU_LOC_METADATA_SOURCE = 0,
    /** Site context info metadata attached to a context. */
    LU_LOC_METADATA_CONTEXT_INFO = 1,
    /** Site context key metadata attached to a context. */
    LU_LOC_METADATA_CONTEXT_KEY = 2
} lu_loc_metadata_slot;

/**
 * Serialized type discriminator of a localization metadata value.
 */
typedef enum lu_loc_metadata_kind {
    /** Unknown or invalid metadata type. */
    LU_LOC_METADATA_KIND_UNKNOWN = 0,
    /** Boolean metadata value. */
    LU_LOC_METADATA_KIND_BOOL = 1,
    /** String metadata value. */
    LU_LOC_METADATA_KIND_STRING = 2,
    /** Array of typed metadata values. */
    LU_LOC_METADATA_KIND_ARRAY = 3,
    /** Nested object of keyed metadata entries. */
    LU_LOC_METADATA_KIND_OBJECT = 4
} lu_loc_metadata_kind;

/**
 * Localization metadata node summary.
 */
typedef struct lu_loc_metadata_value_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Serialized metadata type discriminator (lu_loc_metadata_kind). */
    int32_t type;
    /** Boolean payload when type is boolean. */
    uint8_t bool_value;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Number of object entries when type is object. */
    uint32_t entry_count;
    /** Number of array elements when type is array. */
    uint32_t element_count;
} lu_loc_metadata_value_info;

/**
 * Asset registry dependency bitset selector.
 */
typedef enum lu_asset_registry_bitset {
    /** ImportUsedInGame bitset. */
    LU_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME = 0,
    /** SoftPackageUsedInGame bitset. */
    LU_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME = 1
} lu_asset_registry_bitset;

/* Package metadata section queries. */
/**
 * Returns the number of package metadata object entries.
 */
LU_API uint32_t lu_package_metadata_object_count(lu_package* package);
/**
 * Copies an object metadata key path and tag count.
 *
 * Stored legacy metadata key strings are returned exactly as serialized; no
 * implicit metadata key-remigration table is applied on read.
 */
LU_API lu_status lu_package_get_metadata_object(lu_package* package, uint32_t index,
                                                lu_string* out_object_path, uint32_t* out_tag_count,
                                                lu_error* error);
/**
 * Copies the decoded stored key path for one package metadata object.
 *
 * The returned lu_soft_path_decoded record exposes the stored encoding form:
 * table_index is >= 0 when the metadata key was an indexed soft-object-path
 * table reference and -1 when stored inline; encoding is the resolved
 * LU_SOFT_PATH_ENCODING_* form of the inline path or table entry. Stored
 * components are exposed without lossy reformatting: modern package_name and
 * asset_name name references plus sub_path, legacy FName+FString
 * legacy_asset_path plus sub_path, or legacy single-FString full_path.
 * Names refer to the source package's name table. The existing formatted-path
 * getter is unchanged. On success release out_key with
 * lu_soft_path_decoded_release; out_key remains unchanged on failure. error
 * may be NULL.
 */
LU_API lu_status lu_package_get_metadata_object_key(lu_package* package, uint32_t index,
                                                    lu_soft_path_decoded* out_key, lu_error* error);
/**
 * Copies one key/value tag for a package metadata object.
 *
 * Stored key and value strings are preserved unchanged (no remigration).
 */
LU_API lu_status lu_package_get_metadata_object_tag(lu_package* package, uint32_t object_index,
                                                    uint32_t tag_index, lu_string* out_key,
                                                    lu_string* out_value, lu_error* error);
/**
 * Returns the number of package metadata root entries.
 */
LU_API uint32_t lu_package_metadata_root_count(lu_package* package);
/**
 * Copies a package metadata root key/value entry.
 *
 * Stored key and value strings are preserved unchanged (no remigration).
 */
LU_API lu_status lu_package_get_metadata_root(lu_package* package, uint32_t index,
                                              lu_string* out_key, lu_string* out_value,
                                              lu_error* error);

/* Searchable names queries. */
/**
 * Returns the number of searchable-name map entries.
 */
LU_API uint32_t lu_package_searchable_name_entry_count(lu_package* package);
/**
 * Copies a searchable-name map package index and contained name count.
 */
LU_API lu_status lu_package_get_searchable_name_entry(lu_package* package, uint32_t entry_index,
                                                      int32_t* out_package_index,
                                                      uint32_t* out_name_count, lu_error* error);
/**
 * Copies one searchable name from a map entry.
 */
LU_API lu_status lu_package_get_searchable_name(lu_package* package, uint32_t entry_index,
                                                uint32_t name_index, lu_string* out_name,
                                                lu_error* error);

/* Gatherable text queries. */
/**
 * Returns the number of gatherable text entries.
 */
LU_API uint32_t lu_package_gatherable_text_count(lu_package* package);
/**
 * Copies a gatherable text entry namespace, source string and metadata counts.
 */
LU_API lu_status lu_package_get_gatherable_text_entry(lu_package* package, uint32_t index,
                                                      lu_gatherable_text_info* out_info,
                                                      lu_string* out_namespace,
                                                      lu_string* out_source_string,
                                                      lu_error* error);
/**
 * Copies a gatherable text site context and its metadata counts/flags.
 */
LU_API lu_status lu_package_get_gatherable_text_context(lu_package* package, uint32_t entry_index,
                                                        uint32_t context_index,
                                                        lu_gatherable_text_context_info* out_info,
                                                        lu_string* out_key_name,
                                                        lu_string* out_site_description,
                                                        lu_string* out_dev_notes, lu_error* error);

/* Thumbnail queries. */
/**
 * Returns the number of thumbnail table entries.
 */
LU_API uint32_t lu_package_thumbnail_count(lu_package* package);
/**
 * Copies thumbnail dimensions, encoding, offsets, object class and path.
 */
LU_API lu_status lu_package_get_thumbnail(lu_package* package, uint32_t index,
                                          lu_thumbnail_info* out_info,
                                          lu_string* out_object_class_name,
                                          lu_string* out_object_path, lu_error* error);

/* World tile info queries. */
/**
 * Copies world tile info presence, bounds, layer metadata and parent tile name.
 */
LU_API lu_status lu_package_get_world_tile_info(lu_package* package, lu_world_tile_info* out_info,
                                                lu_string* out_layer_name,
                                                lu_string* out_parent_tile_package_name,
                                                lu_error* error);
/**
 * Copies one world tile LOD record.
 */
LU_API lu_status lu_package_get_world_tile_lod(lu_package* package, uint32_t index,
                                               lu_world_tile_lod_info* out_info, lu_error* error);

/* Package trailer queries. */
/**
 * Copies package trailer summary metadata.
 */
LU_API lu_status lu_package_get_trailer_info(lu_package* package, lu_trailer_info* out_info,
                                             lu_error* error);
/**
 * Copies one package trailer lookup entry and its access-mode label.
 */
LU_API lu_status lu_package_get_trailer_entry(lu_package* package, uint32_t index,
                                              lu_trailer_entry_info* out_info,
                                              lu_string* out_access_mode_name, lu_error* error);

/* Import type hierarchy and offset table queries. */
/**
 * Returns the number of import type hierarchy entries.
 */
LU_API uint32_t lu_package_import_type_hierarchy_count(lu_package* package);
/**
 * Copies an import type hierarchy package index and supertype count.
 */
LU_API lu_status lu_package_get_import_type_hierarchy_entry(lu_package* package, uint32_t index,
                                                            int32_t* out_package_index,
                                                            uint32_t* out_super_type_count,
                                                            lu_error* error);
/**
 * Copies one supertype type-resource name set.
 */
LU_API lu_status lu_package_get_import_type_resource(
    lu_package* package, uint32_t entry_index, uint32_t resource_index, lu_string* out_type_name,
    lu_string* out_package_name, lu_string* out_class_name, lu_string* out_class_package_name,
    lu_error* error);
/**
 * Returns the number of legacy offset table rows.
 */
LU_API uint32_t lu_package_offset_table_row_count(lu_package* package);
/**
 * Copies one legacy offset table row.
 */
LU_API lu_status lu_package_get_offset_table_row(lu_package* package, uint32_t index,
                                                 lu_offset_table_row_info* out_info,
                                                 lu_error* error);
/**
 * Returns the number of primary/overflow offset-table block ranges.
 */
LU_API uint32_t lu_package_offset_table_range_count(lu_package* package);
/**
 * Copies one primary/overflow offset-table block range.
 */
LU_API lu_status lu_package_get_offset_table_range(lu_package* package, uint32_t index,
                                                   lu_offset_table_range_info* out_info,
                                                   lu_error* error);
/**
 * Returns the number of nested offset table offsets.
 */
LU_API uint32_t lu_package_offset_table_nested_offset_count(lu_package* package);
/**
 * Copies one nested offset table offset.
 */
LU_API lu_status lu_package_get_offset_table_nested_offset(lu_package* package, uint32_t index,
                                                           uint64_t* out_offset, lu_error* error);

/* Preload dependency queries. */
/**
 * Returns the number of loaded preload dependency indices.
 */
LU_API uint32_t lu_package_preload_dependency_count(lu_package* package);
/**
 * Copies one preload dependency package index.
 */
LU_API lu_status lu_package_get_preload_dependency(lu_package* package, uint32_t index,
                                                   int32_t* out_package_index, lu_error* error);

/* Derived export metadata queries. */
/**
 * Extracts derived ParentClass/GeneratedClass metadata from an export stream.
 */
LU_API lu_status lu_package_get_export_metadata(lu_package* package, uint32_t export_index,
                                                lu_export_metadata* out_metadata,
                                                lu_string* out_parent_class,
                                                lu_string* out_generated_class, lu_error* error);

/* Diagnostic detail queries. */
/**
 * Copies a diagnostic's severity, category, section, offset and message.
 */
LU_API lu_status lu_package_get_diagnostic_detail(lu_package* package, uint32_t index,
                                                  lu_diagnostic_info* out_info,
                                                  lu_string* out_category, lu_string* out_section,
                                                  lu_string* out_message, lu_error* error);

/* Asset registry dependency bitset queries. */
/**
 * Returns the number of 32-bit storage words in an asset registry bitset.
 *
 * @param package Package handle, or NULL to return 0.
 * @param kind Bitset selector.
 * @return Word count, or 0 for invalid arguments.
 */
LU_API uint32_t lu_package_asset_registry_bitset_word_count(lu_package* package,
                                                            lu_asset_registry_bitset kind);
/**
 * Copies one 32-bit storage word from an asset registry bitset.
 *
 * @param package Non-NULL package handle.
 * @param kind Bitset selector.
 * @param word_index Word index within the bitset.
 * @param out_word Non-NULL output receiving the raw word.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_asset_registry_bitset_word(lu_package* package,
                                                           lu_asset_registry_bitset kind,
                                                           uint32_t word_index, uint32_t* out_word,
                                                           lu_error* error);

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
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_gatherable_text_metadata(
    lu_package* package, uint32_t text_index, uint32_t context_index, lu_loc_metadata_slot slot,
    const uint32_t* path, uint32_t path_length, lu_loc_metadata_value_info* out_info,
    lu_string* out_key, lu_string* out_string, lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_METADATA_SECTIONS_H */
