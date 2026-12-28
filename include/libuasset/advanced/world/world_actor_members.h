// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_ACTOR_MEMBERS_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_ACTOR_MEMBERS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/schema/external_schema.h>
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
UASSET_API uasset_status
uasset_actor_member_arrays_get_info(const uasset_actor_member_arrays* arrays,
                                    uasset_actor_member_arrays_info* out, uasset_error* error);

/** Copies one Children package index. Out unchanged on error. */
UASSET_API uasset_status
uasset_actor_member_arrays_get_child(const uasset_actor_member_arrays* arrays, uint32_t index,
                                     int32_t* out_ref, uasset_error* error);

/** Copies one InstanceComponents package index. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_member_arrays_get_instance_component(
    const uasset_actor_member_arrays* arrays, uint32_t index, int32_t* out_ref,
    uasset_error* error);

/** Copies one BlueprintCreatedComponents package index. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_member_arrays_get_blueprint_created_component(
    const uasset_actor_member_arrays* arrays, uint32_t index, int32_t* out_ref,
    uasset_error* error);

/** Copies one editor Layers FName reference. Out unchanged on error. */
UASSET_API uasset_status
uasset_actor_member_arrays_get_layer(const uasset_actor_member_arrays* arrays, uint32_t index,
                                     uasset_name_ref* out_name, uasset_error* error);

/** Copies metadata for one DataLayerAssets soft object reference. */
UASSET_API uasset_status uasset_actor_member_arrays_get_data_layer_asset_info(
    const uasset_actor_member_arrays* arrays, uint32_t index, uasset_actor_soft_path_info* out,
    uasset_error* error);

/** Copies the rendered path of one DataLayerAssets soft object reference. */
UASSET_API uasset_status uasset_actor_member_arrays_get_data_layer_asset_path(
    const uasset_actor_member_arrays* arrays, uint32_t index, uasset_string* out_path,
    uasset_error* error);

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
    const uasset_package* package, uint32_t export_index,
    uasset_actor_component_member_arrays** out, uasset_error* error);

/** Copies fixed component member presence bit and count. */
UASSET_API uasset_status uasset_actor_component_member_arrays_get_info(
    const uasset_actor_component_member_arrays* arrays,
    uasset_actor_component_member_arrays_info* out, uasset_error* error);

/** Copies one AssetUserData package index. Out unchanged on error. */
UASSET_API uasset_status uasset_actor_component_member_arrays_get_asset_user_data(
    const uasset_actor_component_member_arrays* arrays, uint32_t index, int32_t* out_ref,
    uasset_error* error);

/** Releases a component member arrays handle. NULL is accepted. */
UASSET_API void
uasset_actor_component_member_arrays_release(uasset_actor_component_member_arrays* arrays);

/** Containment classification of one proved Actor export. */
typedef enum uasset_actor_containment_state {
    /** Outer containment could not be determined from local evidence. */
    UASSET_ACTOR_CONTAINMENT_UNKNOWN = 0,
    /** The actor's outer is a proved local Level export. */
    UASSET_ACTOR_CONTAINMENT_LOCAL_LEVEL = 1,
    /** A null outer in an external actor content bundle or EDL package. */
    UASSET_ACTOR_CONTAINMENT_EXTERNAL_PACKAGE = 2,
    /** Other local or imported outer containment, including main-package top-level actors. */
    UASSET_ACTOR_CONTAINMENT_OTHER = 3
} uasset_actor_containment_state;

/** Fixed containment result for one proved Actor export. */
typedef struct uasset_actor_containment_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Containment state (uasset_actor_containment_state). */
    uint32_t state;
    /** Local outer export index when the outer is a local export, otherwise zero. */
    uint32_t outer_export_index;
    /** Nonzero only when the outer is a proved local Level export. */
    uint8_t has_local_level_outer;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Raw stored outer package index (zero for null, negative for import). */
    int32_t outer_ref;
} uasset_actor_containment_info;

/**
 * Queries the stored outer containment of a proved Actor export.
 *
 * The export must be proved to be /Script/Engine.Actor or a local subclass.
 * A local outer proved to be /Script/Engine.Level or a local subclass yields
 * LOCAL_LEVEL with has_local_level_outer set. A null outer yields
 * EXTERNAL_PACKAGE only when this package path classifies as an OFPA external
 * actor content bundle or EDL package; otherwise a null outer (such as a main
 * package top-level actor) and any import outer yield OTHER or UNKNOWN with the
 * raw outer_ref. No owning level is asserted except for a proved local Level
 * outer. Invalid or cyclic outer references fail with
 * UASSET_ERROR_MALFORMED_STRUCTURE. Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_package_query_actor_containment(const uasset_package* package,
                                                                uint32_t actor_export_index,
                                                                uasset_actor_containment_info* out,
                                                                uasset_error* error);

/**
 * Queries the stored outer containment of a proved Actor export with context.
 *
 * Identical to uasset_package_query_actor_containment except that class
 * ancestry proofs may resolve imported classes through the borrowed external
 * schema context. A NULL context is local-only. Context affects class ancestry
 * proof only: imported outer references remain UNKNOWN and malformed or cyclic
 * outer chains remain errors. The context is borrowed for the duration of the
 * call, is never retained or released by the library, and its registered
 * packages must remain alive and immutable. The destination accepts
 * struct_size 0 or at least sizeof(uasset_actor_containment_info); a nonzero
 * smaller size fails with UASSET_ERROR_INVALID_ARGUMENT. All outputs are
 * unchanged on failure.
 *
 * @param package Non-NULL package handle.
 * @param actor_export_index Zero-based export index expected to be an Actor.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Non-NULL destination; unchanged on error.
 * @param error Optional error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_query_actor_containment_with_context(
    const uasset_package* package, uint32_t actor_export_index,
    uasset_external_schema_context* context, uasset_actor_containment_info* out,
    uasset_error* error);

/** Ownership classification for one component export. */
typedef enum uasset_component_owner_state {
    /** The outer chain ended at null with no proved or candidate local Actor. */
    UASSET_COMPONENT_OWNER_NOT_ACTOR = 0,
    /** The outer chain reached the nearest proved local Actor export. */
    UASSET_COMPONENT_OWNER_LOCAL_ACTOR = 1,
    /** An import reference was encountered before any proved local Actor. */
    UASSET_COMPONENT_OWNER_UNRESOLVED_IMPORT = 2,
    /** The outer chain reached null with an unproved local candidate outer. */
    UASSET_COMPONENT_OWNER_LOCAL_UNPROVED = 3
} uasset_component_owner_state;

/** Fixed ownership result for one proved UActorComponent export. */
typedef struct uasset_component_owner_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Ownership state (uasset_component_owner_state). */
    uint32_t state;
    /** Local owner Actor export index when has_actor_export is nonzero. */
    uint32_t actor_export_index;
    /** Nonzero when a proved local Actor export was reached. */
    uint8_t has_actor_export;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Raw package index at the stopping point (import ref, local Actor ref,
     * or the nearest unproved candidate outer ref when LOCAL_UNPROVED). */
    int32_t actor_ref;
} uasset_component_owner_info;

/**
 * Queries the owning Actor of a proved UActorComponent export.
 *
 * The export must be proved to be /Script/Engine.ActorComponent or
 * /Script/Engine.SceneComponent (an exact class or a local subclass proved by
 * the stored class chain). Only the stored outer_index chain is walked;
 * attachment, parent component, Children and object-reference arrays are never
 * used. An outer
 * whose class ancestry is unproved is a candidate, not a confirmed owner:
 * traversal continues until a proved local Actor yields LOCAL_ACTOR (nearest
 * proved Actor) or an import reference yields UNRESOLVED_IMPORT. Reaching null
 * yields LOCAL_UNPROVED with the nearest unproved candidate reference when any
 * candidate was seen, otherwise NOT_ACTOR. Invalid references, cycles, or
 * excessive chain depth fail with UASSET_ERROR_MALFORMED_STRUCTURE. Outputs are
 * unchanged on error.
 */
UASSET_API uasset_status uasset_package_query_component_owner(const uasset_package* package,
                                                              uint32_t component_export_index,
                                                              uasset_component_owner_info* out,
                                                              uasset_error* error);

/**
 * Queries the owning Actor of a proved UActorComponent export with context.
 *
 * Identical to uasset_package_query_component_owner except that class ancestry
 * proofs may resolve imported classes through the borrowed external schema
 * context. A NULL context is local-only. Context affects class ancestry proof
 * only: imported outer references remain UNRESOLVED_IMPORT, malformed or cyclic
 * outer chains remain errors, and attachment or child arrays are never used.
 * The context is borrowed for the duration of the call, is never retained or
 * released by the library, and its registered packages must remain alive and
 * immutable. The destination accepts struct_size 0 or at least
 * sizeof(uasset_component_owner_info); a nonzero smaller size fails with
 * UASSET_ERROR_INVALID_ARGUMENT. All outputs are unchanged on failure.
 *
 * @param package Non-NULL package handle.
 * @param component_export_index Zero-based export index expected to be a component.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Non-NULL destination; unchanged on error.
 * @param error Optional error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_query_component_owner_with_context(
    const uasset_package* package, uint32_t component_export_index,
    uasset_external_schema_context* context, uasset_component_owner_info* out, uasset_error* error);

/** Root-component resolution state for one proved Actor export. */
typedef enum uasset_actor_root_state {
    /** No top-level RootComponent tag was present. */
    UASSET_ACTOR_ROOT_ABSENT = 1,
    /** A top-level RootComponent tag carried SkipSerialize. */
    UASSET_ACTOR_ROOT_SKIPPED = 2,
    /** RootComponent stored a null object reference. */
    UASSET_ACTOR_ROOT_NULL = 3,
    /** RootComponent stored an imported object reference. */
    UASSET_ACTOR_ROOT_IMPORT = 4,
    /** RootComponent referenced a local export that is not a proved, owned SceneComponent. */
    UASSET_ACTOR_ROOT_LOCAL_UNPROVED = 5,
    /** RootComponent referenced a proved local SceneComponent owned by this Actor. */
    UASSET_ACTOR_ROOT_CONFIRMED = 6
} uasset_actor_root_state;

/** Fixed root-component resolution result for one proved Actor export. */
typedef struct uasset_actor_root_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Root resolution state (uasset_actor_root_state). */
    uint32_t state;
    /** Local root SceneComponent export index when has_root_export is nonzero. */
    uint32_t root_export_index;
    /** Nonzero when a local root export was confirmed. */
    uint8_t has_root_export;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Raw stored RootComponent package index (zero when absent/skipped/null). */
    int32_t root_ref;
} uasset_actor_root_info;

/**
 * Resolves the strict reflected RootComponent of a proved Actor export.
 *
 * Reads only a top-level ObjectProperty tag named "RootComponent" from the
 * authoritative tagged frame; duplicate, array-indexed, unknown-flag,
 * binary/native, overridable or wrong-type tags fail. A local target is
 * CONFIRMED only when its class is proved to be /Script/Engine.SceneComponent
 * or a local subclass and its outer_index ownership chain reaches this Actor;
 * known wrong class, wrong owner, or unresolved class ancestry yields
 * LOCAL_UNPROVED rather than resolving. No other actor field is substituted
 * for RootComponent. Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_package_resolve_actor_root_component(const uasset_package* package,
                                                                     uint32_t actor_export_index,
                                                                     uasset_actor_root_info* out,
                                                                     uasset_error* error);

/**
 * Resolves the strict reflected RootComponent of a proved Actor with context.
 *
 * Identical to uasset_package_resolve_actor_root_component except that class
 * ancestry proofs may resolve imported classes through the borrowed external
 * schema context. A NULL context is local-only. Context affects class ancestry
 * proof only: imported RootComponent references remain IMPORT and attachment
 * or child arrays are never substituted. The context is borrowed for the
 * duration of the call, is never retained or released by the library, and its
 * registered packages must remain alive and immutable. The destination accepts
 * struct_size 0 or at least sizeof(uasset_actor_root_info); a nonzero smaller
 * size fails with UASSET_ERROR_INVALID_ARGUMENT. All outputs are unchanged on
 * failure.
 *
 * @param package Non-NULL package handle.
 * @param actor_export_index Zero-based export index expected to be an Actor.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Non-NULL destination; unchanged on error.
 * @param error Optional error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_resolve_actor_root_component_with_context(
    const uasset_package* package, uint32_t actor_export_index,
    uasset_external_schema_context* context, uasset_actor_root_info* out, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_ACTOR_MEMBERS_H */
