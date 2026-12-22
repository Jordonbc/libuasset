#ifndef LIBUASSET_LIBUASSET_DATA_LAYERS_H
#define LIBUASSET_LIBUASSET_DATA_LAYERS_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Runtime state mapping documented for data-layer CVar overrides. */
typedef enum lu_data_layer_runtime_state {
    /** CVar value 0: unloaded. */
    LU_DATA_LAYER_RUNTIME_UNLOADED = 0,
    /** CVar value 1: loaded. */
    LU_DATA_LAYER_RUNTIME_LOADED = 1,
    /** CVar value 2: activated. */
    LU_DATA_LAYER_RUNTIME_ACTIVATED = 2
} lu_data_layer_runtime_state;

/**
 * Maps a documented data-layer override CVar integer to its runtime state.
 *
 * Only 0 (Unloaded), 1 (Loaded) and 2 (Activated) are documented. The spec
 * applies this mapping only in game worlds; this helper performs no world
 * classification and preserves no runtime state itself. On failure out_state
 * is unchanged.
 */
LU_API lu_status lu_data_layer_runtime_state_from_cvar(int32_t cvar_value,
                                                       uint32_t* out_state,
                                                       lu_error* error);

/** Non-fatal consistency findings for AWorldDataLayers stored membership. */
#define LU_WORLD_DATA_LAYERS_ISSUE_DUPLICATE_INSTANCE_REF 0x00000001U
#define LU_WORLD_DATA_LAYERS_ISSUE_ROOT_NOT_IN_INSTANCES 0x00000002U

/**
 * Read-only validation report for one AWorldDataLayers export.
 *
 * The decoder observes stored DataLayerInstances set members and
 * RootExternalDataLayerInstance without modifying them. Membership flags are
 * diagnostic observations, not writer normalization. Unspecified deprecated
 * mapping fields and ExternalPackageDataLayerInstances native-only fields
 * remain opaque.
 */
typedef struct lu_world_data_layers_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Bitwise union of LU_WORLD_DATA_LAYERS_ISSUE_* values. */
    uint32_t issue_flags;
    /** Total retained DataLayerInstances elements (including duplicates). */
    uint32_t instance_count;
    /** Number of distinct retained DataLayerInstances package indices. */
    uint32_t unique_instance_count;
    /** Number of duplicate retained references after the first occurrence. */
    uint32_t duplicate_instance_ref_count;
    /** Number of retained references classified as NULL. */
    uint32_t null_instance_ref_count;
    /** Number of retained references classified as local exports. */
    uint32_t export_instance_ref_count;
    /** Number of retained references classified as imports. */
    uint32_t import_instance_ref_count;
    /** Stored RootExternalDataLayerInstance package index when present. */
    int32_t root_external_data_layer_ref;
    /** lu_reference_kind of the root reference when has_root_external_data_layer. */
    uint32_t root_reference_kind;
    /** Nonzero when DataLayerInstances was present. */
    uint8_t has_data_layer_instances;
    /** Nonzero when RootExternalDataLayerInstance was present. */
    uint8_t has_root_external_data_layer;
    /** Nonzero when the root reference classified as valid (not invalid). */
    uint8_t root_is_valid;
    /** Nonzero when the root reference classified as NULL. */
    uint8_t root_is_null;
    /** Nonzero when the stored root package index occurs in DataLayerInstances. */
    uint8_t root_in_instances;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_world_data_layers_validation;

/**
 * Validates stored AWorldDataLayers membership without changing the package.
 *
 * Requires the export class to resolve to /Script/Engine.WorldDataLayers and
 * uses the existing reflected-field decoder for booleans, DataLayerInstances
 * set and RootExternalDataLayerInstance. Each retained set reference and the
 * root reference are classified against the package tables; invalid package
 * indices fail with MALFORMED_PROPERTY as part of value decoding. Duplicate
 * set references and a valid non-null root missing from the set are reported
 * in issue_flags. Missing fields succeed with presence flags clear. Outputs
 * are unchanged on failure; error may be NULL.
 */
LU_API lu_status lu_package_validate_world_data_layers_membership(
    const lu_package* package, uint32_t export_index,
    lu_world_data_layers_validation* out, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
