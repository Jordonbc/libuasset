#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_ACTOR_MEMBERS_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_ACTOR_MEMBERS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Fixed presence bits and counts for documented AActor array members.
 *
 * Children, InstanceComponents and BlueprintCreatedComponents are decoded as
 * top-level ArrayProperty values of ordinary object references. Layers is
 * decoded as a top-level ArrayProperty of FName values. DataLayerAssets is
 * decoded as a top-level ArrayProperty of soft object references without
 * resolving the referenced data layer assets. Missing or skipped fields
 * succeed with the corresponding presence bit clear.
 */
typedef struct uasset_actor_member_arrays_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of decoded Children object references. */
    uint32_t children_count;
    /** Number of decoded InstanceComponents object references. */
    uint32_t instance_components_count;
    /** Number of decoded BlueprintCreatedComponents object references. */
    uint32_t blueprint_created_components_count;
    /** Number of decoded Layers FName references. */
    uint32_t layers_count;
    /** Number of decoded DataLayerAssets soft object references. */
    uint32_t data_layer_assets_count;
    /** Nonzero when Children was present and decoded. */
    uint8_t has_children;
    /** Nonzero when InstanceComponents was present and decoded. */
    uint8_t has_instance_components;
    /** Nonzero when BlueprintCreatedComponents was present and decoded. */
    uint8_t has_blueprint_created_components;
    /** Nonzero when editor Layers was present and decoded. */
    uint8_t has_layers;
    /** Nonzero when DataLayerAssets was present and decoded. */
    uint8_t has_data_layer_assets;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_actor_member_arrays_info;

/**
 * Decoded metadata for one DataLayerAssets soft object reference.
 *
 * The stored soft path representation is preserved. Modern direct paths carry
 * package and asset FName references; legacy path variants leave those name
 * fields zero and are surfaced through the rendered path getter instead.
 */
typedef struct uasset_actor_soft_path_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Soft object path table index, or -1 for inline storage. */
    int32_t table_index;
    /** Stored soft package FName when has_soft_path_names is nonzero. */
    uasset_name_ref soft_package_name;
    /** Stored soft asset FName when has_soft_path_names is nonzero. */
    uasset_name_ref soft_asset_name;
    /** Nonzero when table_index refers to the package soft object path table. */
    uint8_t has_table_index;
    /** Nonzero when package and asset FName references were stored directly. */
    uint8_t has_soft_path_names;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_actor_soft_path_info;

/** Opaque decoded AActor array members. */
typedef struct uasset_actor_member_arrays uasset_actor_member_arrays;

/**
 * Decodes documented AActor array members from a tagged property frame.
 *
 * Reads Children, InstanceComponents, BlueprintCreatedComponents, editor
 * Layers and DataLayerAssets from an actor or derived actor export. Each field
 * must be an ArrayProperty with the documented element form when present.
 * Ordinary object-reference elements must have valid package-table indices;
 * soft object references preserve their stored path form. Duplicate or
 * array-indexed field names, mismatched property types and malformed values
 * fail. Unknown or unsupported field layouts are never reinterpreted. Outputs
 * are unchanged on failure; release success with
 * uasset_actor_member_arrays_release. No actor graph traversal, component
 * ownership validation or data layer asset resolution is performed.
 */
UASSET_API uasset_status uasset_package_decode_actor_member_arrays(const uasset_package* package,
                                                       uint32_t export_index,
                                                       uasset_actor_member_arrays** out,
                                                       uasset_error* error);

/** Copies fixed actor member presence bits and counts. */
UASSET_API uasset_status uasset_actor_member_arrays_get_info(const uasset_actor_member_arrays* arrays,
                                                 uasset_actor_member_arrays_info* out, uasset_error* error);

/** Copies one Children package index. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_member_arrays_get_child(const uasset_actor_member_arrays* arrays,
                                                  uint32_t index, int32_t* out_ref,
                                                  uasset_error* error);

/** Copies one InstanceComponents package index. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_member_arrays_get_instance_component(const uasset_actor_member_arrays* arrays,
                                                               uint32_t index, int32_t* out_ref,
                                                               uasset_error* error);

/** Copies one BlueprintCreatedComponents package index. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_member_arrays_get_blueprint_created_component(
    const uasset_actor_member_arrays* arrays, uint32_t index, int32_t* out_ref, uasset_error* error);

/** Copies one editor Layers FName reference. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_member_arrays_get_layer(const uasset_actor_member_arrays* arrays,
                                                  uint32_t index, uasset_name_ref* out_name,
                                                  uasset_error* error);

/** Copies metadata for one DataLayerAssets soft object reference. */
UASSET_API uasset_status uasset_actor_member_arrays_get_data_layer_asset_info(
    const uasset_actor_member_arrays* arrays, uint32_t index, uasset_actor_soft_path_info* out,
    uasset_error* error);

/** Copies the rendered path of one DataLayerAssets soft object reference. */
UASSET_API uasset_status uasset_actor_member_arrays_get_data_layer_asset_path(
    const uasset_actor_member_arrays* arrays, uint32_t index, uasset_string* out_path, uasset_error* error);

/** Releases an actor member arrays handle. NULL is accepted. */
UASSET_API void uasset_actor_member_arrays_release(uasset_actor_member_arrays* arrays);

/** Fixed presence bit and count for documented UActorComponent array members. */
typedef struct uasset_actor_component_member_arrays_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of decoded AssetUserData object references. */
    uint32_t asset_user_data_count;
    /** Nonzero when AssetUserData was present and decoded. */
    uint8_t has_asset_user_data;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_actor_component_member_arrays_info;

/** Opaque decoded UActorComponent array members. */
typedef struct uasset_actor_component_member_arrays uasset_actor_component_member_arrays;

/**
 * Decodes the documented AssetUserData array from a component export.
 *
 * AssetUserData must be a top-level ArrayProperty of ordinary object
 * references with valid package-table indices when present. Missing or skipped
 * fields succeed with has_asset_user_data clear. Duplicate or array-indexed
 * field names, mismatched property types and malformed values fail. Outputs
 * are unchanged on failure; release success with
 * uasset_actor_component_member_arrays_release. Referenced user-data objects are
 * not traversed or decoded.
 */
UASSET_API uasset_status uasset_package_decode_actor_component_member_arrays(
    const uasset_package* package, uint32_t export_index, uasset_actor_component_member_arrays** out,
    uasset_error* error);

/** Copies fixed component member presence bit and count. */
UASSET_API uasset_status uasset_actor_component_member_arrays_get_info(
    const uasset_actor_component_member_arrays* arrays, uasset_actor_component_member_arrays_info* out,
    uasset_error* error);

/** Copies one AssetUserData package index. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_component_member_arrays_get_asset_user_data(
    const uasset_actor_component_member_arrays* arrays, uint32_t index, int32_t* out_ref,
    uasset_error* error);

/** Releases a component member arrays handle. NULL is accepted. */
UASSET_API void uasset_actor_component_member_arrays_release(uasset_actor_component_member_arrays* arrays);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_ACTOR_MEMBERS_H */
