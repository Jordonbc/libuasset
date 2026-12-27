// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_DATA_LAYERS_H
#define LIBUASSET_ADVANCED_WORLD_DATA_LAYERS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Runtime state mapping documented for data-layer CVar overrides. */
typedef enum uasset_data_layer_runtime_state {
    /** CVar value 0: unloaded. */
    UASSET_DATA_LAYER_RUNTIME_UNLOADED = 0,
    /** CVar value 1: loaded. */
    UASSET_DATA_LAYER_RUNTIME_LOADED = 1,
    /** CVar value 2: activated. */
    UASSET_DATA_LAYER_RUNTIME_ACTIVATED = 2
} uasset_data_layer_runtime_state;

/**
 * Maps a documented data-layer override CVar integer to its runtime state.
 *
 * Only 0 (Unloaded), 1 (Loaded) and 2 (Activated) are documented. The spec
 * applies this mapping only in game worlds; this helper performs no world
 * classification and preserves no runtime state itself. On failure out_state
 * is unchanged.
 */
UASSET_API uasset_status uasset_data_layer_runtime_state_from_cvar(int32_t cvar_value,
                                                                   uint32_t* out_state,
                                                                   uasset_error* error);

/** Non-fatal consistency findings for AWorldDataLayers stored membership. */
#define UASSET_WORLD_DATA_LAYERS_ISSUE_DUPLICATE_INSTANCE_REF 0x00000001U
#define UASSET_WORLD_DATA_LAYERS_ISSUE_ROOT_NOT_IN_INSTANCES 0x00000002U

/**
 * Read-only validation report for one AWorldDataLayers export.
 *
 * The decoder observes stored DataLayerInstances set members and
 * RootExternalDataLayerInstance without modifying them. Membership flags are
 * diagnostic observations, not writer normalization. Unspecified deprecated
 * mapping fields and ExternalPackageDataLayerInstances native-only fields
 * remain opaque.
 */
typedef struct uasset_world_data_layers_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Bitwise union of UASSET_WORLD_DATA_LAYERS_ISSUE_* values. */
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
    /** uasset_reference_kind of the root reference when has_root_external_data_layer. */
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
} uasset_world_data_layers_validation;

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
UASSET_API uasset_status uasset_package_validate_world_data_layers_membership(
    const uasset_package* package, uint32_t export_index, uasset_world_data_layers_validation* out,
    uasset_error* error);

/** Source field of one package-local data-layer membership observation. */
typedef enum uasset_data_layer_membership_source_kind {
    /** AWorldDataLayers DataLayerInstances set object reference. */
    UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_WORLD_DATA_LAYERS_INSTANCE = 1,
    /** Actor DataLayerAssets soft object reference. */
    UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DATA_LAYER_ASSET = 2,
    /** Actor descriptor DataLayers FName entry. */
    UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_ACTOR_DESCRIPTOR = 3,
    /** Runtime cell DataLayers FDataLayerInstanceNames entry. */
    UASSET_DATA_LAYER_MEMBERSHIP_SOURCE_RUNTIME_CELL = 4
} uasset_data_layer_membership_source_kind;

/** No correlation/diagnostic rule is specified for this cross-export relationship. */
#define UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_CORRELATION_RULE_UNSPECIFIED 0x00000001U
/** The stored reference targets an import or another package not opened here. */
#define UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_EXTERNAL_REFERENCE 0x00000002U
/** A non-null stored reference or path has no resolvable local name text. */
#define UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_NO_LOCAL_NAME 0x00000004U

/** One read-only cross-export data-layer membership observation. */
typedef struct uasset_data_layer_membership_entry_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Source kind value (uasset_data_layer_membership_source_kind). */
    uint32_t source_kind;
    /** Source export index, or UINT32_MAX when only a registry object applies. */
    uint32_t source_export_index;
    /** Package-local asset-registry object index for descriptors, else UINT32_MAX. */
    uint32_t source_object_index;
    /** Zero-based entry ordinal within the source field or list. */
    uint32_t source_ordinal;
    /** Bitwise union of UASSET_DATA_LAYER_MEMBERSHIP_UNRESOLVED_* flags. */
    uint32_t unresolved_flags;
    /** Stored package index for world-data-layers entries; zero otherwise. */
    int32_t stored_package_index;
    /** Soft object path table index for actor soft paths, or -1 when inline/none. */
    int32_t soft_path_table_index;
    /** uasset_reference_kind for stored package indices; zero for other sources. */
    uint32_t reference_kind;
    /** Local resolved export index for world-data-layers entries, else UINT32_MAX. */
    uint32_t resolved_export_index;
    /** Stored FName for descriptor/runtime-cell names; zero for reference sources. */
    uasset_name_ref stored_name;
    /** Inline soft-path package FName when has_soft_path_names is nonzero. */
    uasset_name_ref soft_package_name;
    /** Inline soft-path asset FName when has_soft_path_names is nonzero. */
    uasset_name_ref soft_asset_name;
    /** Nonzero when text getter yields a stored/resolved name or path. */
    uint8_t has_text;
    /** Nonzero when soft-path package/asset names were stored inline. */
    uint8_t has_soft_path_names;
    /** Nonzero when a local world-data-layers target resolves to DataLayerInstance. */
    uint8_t local_class_matches_data_layer_instance;
    /** Nonzero when text resolves from the export's local object name. */
    uint8_t text_is_local_export_name;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_data_layer_membership_entry_info;

/** Package-local structured summary of cross-export data-layer observations. */
typedef struct uasset_world_data_layers_consistency_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Total exports inspected. */
    uint32_t export_count;
    /** Exports resolving exactly to /Script/Engine.WorldDataLayers. */
    uint32_t world_data_layers_export_count;
    /** Exports resolving exactly to /Script/Engine.DataLayerInstance. */
    uint32_t data_layer_instance_export_count;
    /** Exports whose class is or derives from /Script/Engine.Actor. */
    uint32_t actor_export_count;
    /** Exports resolving exactly to /Script/Engine.WorldPartitionRuntimeCell. */
    uint32_t runtime_cell_export_count;
    /** Package-local actor metadata registry matches discovered. */
    uint32_t actor_registry_match_count;
    /** Actor metadata descriptors decoded with complete gate streams. */
    uint32_t descriptor_decoded_count;
    /** Actor metadata matches skipped because gates/metadata were unavailable. */
    uint32_t descriptor_skipped_count;
    /** Total membership observation entries in the report. */
    uint32_t entry_count;
    /** World-data-layers instance reference entries. */
    uint32_t world_data_layers_instance_entry_count;
    /** Actor DataLayerAssets soft-path entries. */
    uint32_t actor_data_layer_asset_entry_count;
    /** Actor descriptor DataLayers name entries. */
    uint32_t actor_descriptor_entry_count;
    /** Runtime cell DataLayers name entries. */
    uint32_t runtime_cell_entry_count;
    /** Entries with any unresolved flag set. */
    uint32_t unresolved_entry_count;
    /** Entries marked as external/unopened references. */
    uint32_t external_unresolved_entry_count;
    /** Nonzero when at least one AWorldDataLayers export exists. */
    uint8_t has_world_data_layers_export;
    /** Nonzero when at least one local DataLayerInstance export exists. */
    uint8_t has_data_layer_instance_export;
    /** Nonzero when at least one actor DataLayerAssets entry exists. */
    uint8_t has_actor_data_layer_assets;
    /** Nonzero when at least one actor descriptor DataLayers entry exists. */
    uint8_t has_actor_descriptor_entries;
    /** Nonzero when at least one runtime cell DataLayers entry exists. */
    uint8_t has_runtime_cell_entries;
    /** Nonzero when correlation rules were fully specified (currently always 0). */
    uint8_t correlation_rules_specified;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_world_data_layers_consistency_info;

/** Opaque read-only cross-export data-layer membership report. */
typedef struct uasset_world_data_layers_consistency_report
    uasset_world_data_layers_consistency_report;

/**
 * Collects package-local cross-export data-layer membership observations.
 *
 * Inspects one package only: AWorldDataLayers DataLayerInstances references,
 * actor DataLayerAssets soft paths, ActorMetaData descriptor DataLayers names
 * and WorldPartitionRuntimeCell DataLayers names using existing decoders.
 * Exports are recognised by exact /Script/Engine.WorldDataLayers,
 * /Script/Engine.DataLayerInstance and /Script/Engine.WorldPartitionRuntimeCell
 * class paths; actor exports are recognised by local class-chain derivation
 * from /Script/Engine.Actor. External packages are never opened. Because the
 * format specifications do not define exact cross-export consistency/diagnosis
 * rules beyond requiring consistency, this function does not emit invented
 * pass/fail issue flags; it reports every observed membership entry with
 * explicit unresolved markers and sets correlation_rules_specified to zero.
 * Descriptor decoding requires explicit gate versions supplied by the caller.
 * When versions is non-NULL they are validated as for descriptor decoding and
 * used for every descriptor. When versions is NULL, the ActorMetaData wrapper
 * resolver maps only documented custom-version GUID keys and cannot populate
 * the four descriptor-required streams, so descriptor decoding is skipped and
 * counted in descriptor_skipped_count. Wrapper custom-version entries are
 * validated for malformed structure/versions even when explicit versions are
 * supplied, and malformed actor-registry metadata fails closed with a
 * structured error. Malformed stored values/references fail with outputs
 * unchanged. Release success with
 * uasset_world_data_layers_consistency_report_release.
 */
UASSET_API uasset_status uasset_package_validate_data_layer_membership_consistency(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_world_data_layers_consistency_report** out_report, uasset_error* error);

/** Copies the structured consistency summary. Output unchanged on error. */
UASSET_API uasset_status uasset_world_data_layers_consistency_report_get_info(
    const uasset_world_data_layers_consistency_report* report,
    uasset_world_data_layers_consistency_info* out_info, uasset_error* error);

/** Returns the entry count, or 0 for NULL report. */
UASSET_API uint32_t uasset_world_data_layers_consistency_report_entry_count(
    const uasset_world_data_layers_consistency_report* report);

/**
 * Copies one membership observation and its owned text representation.
 *
 * out_info and out_text are required. out_text receives resolved FName text,
 * rendered soft path text or a local export object name depending on source,
 * released with uasset_string_release. Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_world_data_layers_consistency_report_get_entry(
    const uasset_world_data_layers_consistency_report* report, uint32_t index,
    uasset_data_layer_membership_entry_info* out_info, uasset_string* out_text,
    uasset_error* error);

/** Releases a cross-export consistency report. NULL is accepted. */
UASSET_API void uasset_world_data_layers_consistency_report_release(
    uasset_world_data_layers_consistency_report* report);

#ifdef __cplusplus
}
#endif
#endif
