#ifndef LIBUASSET_LIBUASSET_METADATA_SECTIONS_H
#define LIBUASSET_LIBUASSET_METADATA_SECTIONS_H

#include <libuasset/libuasset.h>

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

/* Package metadata section queries. */
LU_API uint32_t lu_package_metadata_object_count(lu_package* package);
LU_API lu_status lu_package_get_metadata_object(lu_package* package, uint32_t index,
                                                lu_string* out_object_path,
                                                uint32_t* out_tag_count, lu_error* error);
LU_API lu_status lu_package_get_metadata_object_tag(lu_package* package, uint32_t object_index,
                                                    uint32_t tag_index, lu_string* out_key,
                                                    lu_string* out_value, lu_error* error);
LU_API uint32_t lu_package_metadata_root_count(lu_package* package);
LU_API lu_status lu_package_get_metadata_root(lu_package* package, uint32_t index,
                                              lu_string* out_key, lu_string* out_value,
                                              lu_error* error);

/* Searchable names queries. */
LU_API uint32_t lu_package_searchable_name_entry_count(lu_package* package);
LU_API lu_status lu_package_get_searchable_name_entry(lu_package* package, uint32_t entry_index,
                                                      int32_t* out_package_index,
                                                      uint32_t* out_name_count, lu_error* error);
LU_API lu_status lu_package_get_searchable_name(lu_package* package, uint32_t entry_index,
                                                uint32_t name_index, lu_string* out_name,
                                                lu_error* error);

/* Gatherable text queries. */
LU_API uint32_t lu_package_gatherable_text_count(lu_package* package);
LU_API lu_status lu_package_get_gatherable_text_entry(lu_package* package, uint32_t index,
                                                      lu_gatherable_text_info* out_info,
                                                      lu_string* out_namespace,
                                                      lu_string* out_source_string,
                                                      lu_error* error);
LU_API lu_status lu_package_get_gatherable_text_context(
    lu_package* package, uint32_t entry_index, uint32_t context_index,
    lu_gatherable_text_context_info* out_info, lu_string* out_key_name,
    lu_string* out_site_description, lu_string* out_dev_notes, lu_error* error);

/* Thumbnail queries. */
LU_API uint32_t lu_package_thumbnail_count(lu_package* package);
LU_API lu_status lu_package_get_thumbnail(lu_package* package, uint32_t index,
                                          lu_thumbnail_info* out_info,
                                          lu_string* out_object_class_name,
                                          lu_string* out_object_path, lu_error* error);

/* World tile info queries. */
LU_API lu_status lu_package_get_world_tile_info(lu_package* package,
                                                lu_world_tile_info* out_info,
                                                lu_string* out_layer_name,
                                                lu_string* out_parent_tile_package_name,
                                                lu_error* error);
LU_API lu_status lu_package_get_world_tile_lod(lu_package* package, uint32_t index,
                                               lu_world_tile_lod_info* out_info,
                                               lu_error* error);

/* Package trailer queries. */
LU_API lu_status lu_package_get_trailer_info(lu_package* package, lu_trailer_info* out_info,
                                             lu_error* error);
LU_API lu_status lu_package_get_trailer_entry(lu_package* package, uint32_t index,
                                              lu_trailer_entry_info* out_info,
                                              lu_string* out_access_mode_name, lu_error* error);

/* Import type hierarchy and offset table queries. */
LU_API uint32_t lu_package_import_type_hierarchy_count(lu_package* package);
LU_API lu_status lu_package_get_import_type_hierarchy_entry(lu_package* package, uint32_t index,
                                                            int32_t* out_package_index,
                                                            uint32_t* out_super_type_count,
                                                            lu_error* error);
LU_API lu_status lu_package_get_import_type_resource(lu_package* package, uint32_t entry_index,
                                                     uint32_t resource_index,
                                                     lu_string* out_type_name,
                                                     lu_string* out_package_name,
                                                     lu_string* out_class_name,
                                                     lu_string* out_class_package_name,
                                                     lu_error* error);
LU_API uint32_t lu_package_offset_table_row_count(lu_package* package);
LU_API lu_status lu_package_get_offset_table_row(lu_package* package, uint32_t index,
                                                 lu_offset_table_row_info* out_info,
                                                 lu_error* error);
LU_API uint32_t lu_package_offset_table_nested_offset_count(lu_package* package);
LU_API lu_status lu_package_get_offset_table_nested_offset(lu_package* package, uint32_t index,
                                                           uint64_t* out_offset, lu_error* error);

/* Preload dependency queries. */
LU_API uint32_t lu_package_preload_dependency_count(lu_package* package);
LU_API lu_status lu_package_get_preload_dependency(lu_package* package, uint32_t index,
                                                   int32_t* out_package_index, lu_error* error);

/* Derived export metadata queries. */
LU_API lu_status lu_package_get_export_metadata(lu_package* package, uint32_t export_index,
                                                lu_export_metadata* out_metadata,
                                                lu_string* out_parent_class,
                                                lu_string* out_generated_class, lu_error* error);

/* Diagnostic detail queries. */
LU_API lu_status lu_package_get_diagnostic_detail(lu_package* package, uint32_t index,
                                                  lu_diagnostic_info* out_info,
                                                  lu_string* out_category, lu_string* out_section,
                                                  lu_string* out_message, lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_LIBUASSET_METADATA_SECTIONS_H */
