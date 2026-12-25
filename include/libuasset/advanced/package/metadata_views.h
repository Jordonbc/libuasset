#ifndef LIBUASSET_ADVANCED_PACKAGE_METADATA_VIEWS_H
#define LIBUASSET_ADVANCED_PACKAGE_METADATA_VIEWS_H

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Borrowed metadata string APIs.
 *
 * These getters return lu_fstring_view views of stored FString fields without
 * copying or converting their payload. The view form and raw ANSI or UTF-16
 * units follow lu_fstring_view conventions and remain valid until the package
 * is mutated or released. Callers must not release or mutate view pointers.
 * Empty canonical strings report LU_FSTRING_EMPTY with zero units and null
 * pointers; legacy empty forms retain their stored form with zero units.
 * Name-reference views return LU_ERROR_UNSUPPORTED_OPERATION when the reference
 * carries a nonzero FName number, because appending the numeric suffix would
 * require materialization. On failure outputs are unchanged.
 */
LU_API lu_status lu_package_get_name_view(const lu_package* package, uint32_t name_index,
                                          lu_fstring_view* out, lu_error* error);

/** Borrows the summary package name FString view. */
LU_API lu_status lu_package_get_package_name_view(const lu_package* package, lu_fstring_view* out,
                                                  lu_error* error);

/** Borrows the summary localization ID FString view. */
LU_API lu_status lu_package_get_localization_id_view(const lu_package* package,
                                                     lu_fstring_view* out, lu_error* error);

/** Borrows one AdditionalPackagesToCook FString view. */
LU_API lu_status lu_package_get_additional_package_view(const lu_package* package, uint32_t index,
                                                        lu_fstring_view* out, lu_error* error);

/** Borrows one searchable-name FName text view. */
LU_API lu_status lu_package_get_searchable_name_view(const lu_package* package,
                                                     uint32_t entry_index, uint32_t name_index,
                                                     lu_fstring_view* out, lu_error* error);

/** Borrows asset registry object path/class name views and tag count. */
LU_API lu_status lu_package_get_asset_registry_object_views(
    const lu_package* package, uint32_t index, lu_fstring_view* out_object_path,
    lu_fstring_view* out_class_name, uint32_t* out_tag_count, lu_error* error);

/** Borrows one asset registry tag key/value FString view pair. */
LU_API lu_status lu_package_get_asset_registry_tag_views(const lu_package* package,
                                                         uint32_t object_index, uint32_t tag_index,
                                                         lu_fstring_view* out_key,
                                                         lu_fstring_view* out_value,
                                                         lu_error* error);

/** Borrows one package metadata object tag key/value view pair. */
LU_API lu_status lu_package_get_metadata_object_tag_views(const lu_package* package,
                                                          uint32_t object_index, uint32_t tag_index,
                                                          lu_fstring_view* out_key,
                                                          lu_fstring_view* out_value,
                                                          lu_error* error);

/** Borrows one package metadata root key/value view pair. */
LU_API lu_status lu_package_get_metadata_root_views(const lu_package* package, uint32_t index,
                                                    lu_fstring_view* out_key,
                                                    lu_fstring_view* out_value, lu_error* error);

/** Borrows gatherable text namespace and source string views. */
LU_API lu_status lu_package_get_gatherable_text_entry_views(const lu_package* package,
                                                            uint32_t index,
                                                            lu_fstring_view* out_namespace,
                                                            lu_fstring_view* out_source_string,
                                                            lu_error* error);

/** Borrows gatherable text context key/site/dev-notes FString views. */
LU_API lu_status lu_package_get_gatherable_text_context_views(
    const lu_package* package, uint32_t entry_index, uint32_t context_index,
    lu_fstring_view* out_key_name, lu_fstring_view* out_site_description,
    lu_fstring_view* out_dev_notes, lu_error* error);

/** Borrows thumbnail object class name and object path views. */
LU_API lu_status lu_package_get_thumbnail_views(const lu_package* package, uint32_t index,
                                                lu_fstring_view* out_object_class_name,
                                                lu_fstring_view* out_object_path, lu_error* error);

/** Borrows world tile layer name and parent tile package name views. */
LU_API lu_status lu_package_get_world_tile_views(const lu_package* package,
                                                 lu_fstring_view* out_layer_name,
                                                 lu_fstring_view* out_parent_tile_package_name,
                                                 lu_error* error);

/**
 * Borrows one import type hierarchy resource's four NameRef text views.
 *
 * Returns LU_ERROR_UNSUPPORTED_OPERATION when any reference has a nonzero
 * FName number. Outputs are unchanged on failure.
 */
LU_API lu_status lu_package_get_import_type_resource_views(
    const lu_package* package, uint32_t entry_index, uint32_t resource_index,
    lu_fstring_view* out_type_name, lu_fstring_view* out_package_name,
    lu_fstring_view* out_class_name, lu_fstring_view* out_class_package_name, lu_error* error);

/**
 * Borrows one asset registry extra package dependency name view and flags.
 *
 * Returns LU_ERROR_UNSUPPORTED_OPERATION when the stored NameRef has a nonzero
 * FName number. Outputs are unchanged on failure.
 */
LU_API lu_status lu_package_get_asset_registry_extra_dependency_views(const lu_package* package,
                                                                      uint32_t index,
                                                                      lu_fstring_view* out_name,
                                                                      uint32_t* out_flags,
                                                                      lu_error* error);

/**
 * Borrows localization metadata key/string views and node summary by path.
 *
 * An empty path reports the root object summary with both views canonical
 * empty. Array-element results have a canonical empty key view. Outputs are
 * unchanged on failure.
 */
LU_API lu_status lu_package_get_gatherable_text_metadata_views(
    const lu_package* package, uint32_t text_index, uint32_t context_index,
    lu_loc_metadata_slot slot, const uint32_t* path, uint32_t path_length,
    lu_loc_metadata_value_info* out_info, lu_fstring_view* out_key, lu_fstring_view* out_string,
    lu_error* error);

/**
 * Borrows custom version info, optional friendly-name view and registered-name
 * view. Registered names are process-lifetime registry strings. Outputs are
 * unchanged on failure.
 */
LU_API lu_status lu_package_get_custom_version_views(const lu_package* package, uint32_t index,
                                                     lu_custom_version_info* out_info,
                                                     lu_fstring_view* out_friendly_name,
                                                     lu_fstring_view* out_registered_name,
                                                     lu_error* error);

/**
 * Borrows the saved-by/compatible engine version branch FString view.
 *
 * Legacy-derived or absent versions report a canonical empty view. Outputs are
 * unchanged on failure.
 */
LU_API lu_status lu_package_get_engine_version_branch_view(const lu_package* package,
                                                           lu_engine_version_kind kind,
                                                           lu_fstring_view* out, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_METADATA_VIEWS_H */
