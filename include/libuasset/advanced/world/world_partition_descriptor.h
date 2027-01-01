// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_DESCRIPTOR_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_DESCRIPTOR_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Stored World Partition/level custom-version gate values.
 *
 * The four descriptor-layout streams (FFortniteMainBranchObjectVersion,
 * FFortniteSeasonBranchObjectVersion, FUE5ReleaseStreamObjectVersion and
 * FUE5MainStreamObjectVersion) must be present for descriptor decoding;
 * missing required streams fail closed instead of guessing a legacy branch.
 * The resolver helper maps only documented custom-version GUID keys and
 * reports completeness over those four descriptor streams, so it cannot by
 * itself make descriptor decoding possible; callers that need descriptor
 * decoding must populate the missing streams explicitly.
 * Numeric values are the documented gate ordinals from Specification 28 §5.
 */
typedef struct uasset_world_partition_versions {
    /** Size of this structure in bytes, set by the caller/library. */
    uint32_t struct_size;
    /** FFortniteMainBranchObjectVersion value. */
    int32_t fortnite_main;
    /** FFortniteSeasonBranchObjectVersion value. */
    int32_t fortnite_season;
    /** FUE5ReleaseStreamObjectVersion value. */
    int32_t ue5_release;
    /** FUE5MainStreamObjectVersion value. */
    int32_t ue5_main;
    /** FUE5SpecialProjectStreamObjectVersion value. */
    int32_t ue5_special;
    /** FFortniteReleaseBranchCustomObjectVersion value. */
    int32_t fortnite_release;
    /** FReleaseObjectVersion value (documented GUID key). */
    int32_t release;
    /** FEditorObjectVersion value (documented GUID key). */
    int32_t editor;
    /** FBlueprintsObjectVersion value (documented GUID key). */
    int32_t blueprints;
    /** FCoreObjectVersion value (documented GUID key). */
    int32_t core;
    /** WorldSettingVer value (documented GUID key). */
    int32_t world_setting;
    /** Nonzero when fortnite_main is present. */
    uint8_t has_fortnite_main;
    /** Nonzero when fortnite_season is present. */
    uint8_t has_fortnite_season;
    /** Nonzero when ue5_release is present. */
    uint8_t has_ue5_release;
    /** Nonzero when ue5_main is present. */
    uint8_t has_ue5_main;
    /** Nonzero when ue5_special is present. */
    uint8_t has_ue5_special;
    /** Nonzero when fortnite_release is present. */
    uint8_t has_fortnite_release;
    /** Nonzero when release is present. */
    uint8_t has_release;
    /** Nonzero when editor is present. */
    uint8_t has_editor;
    /** Nonzero when blueprints is present. */
    uint8_t has_blueprints;
    /** Nonzero when core is present. */
    uint8_t has_core;
    /** Nonzero when world_setting is present. */
    uint8_t has_world_setting;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_world_partition_versions;

/**
 * Fills known custom-version streams from an ActorMetaData wrapper.
 *
 * Maps only documented GUID keys (FFortniteMainBranchObjectVersion,
 * FFortniteReleaseBranchCustomObjectVersion, FReleaseObjectVersion,
 * FEditorObjectVersion, FBlueprintsObjectVersion, FCoreObjectVersion and
 * WorldSettingVer) into the gate struct. The FUE5Main/UE5Release/
 * FortniteSeason/UE5Special GUID keys are not enumerated by the specification
 * documents, so those four descriptor-required streams are never populated by
 * this helper. out_complete reports 1 only when all four descriptor-required
 * streams are present in out_versions, which this helper alone cannot achieve;
 * callers that need descriptor decoding must supply those values explicitly.
 * Duplicate custom-version keys are rejected with
 * UASSET_ERROR_MALFORMED_STRUCTURE; outputs are unchanged on failure.
 */
UASSET_API uasset_status uasset_actor_metadata_resolve_wp_versions(
    const uasset_actor_metadata* metadata, uasset_world_partition_versions* out_versions,
    uint8_t* out_complete, uasset_error* error);

/**
 * Fills known custom-version streams from the package summary.
 *
 * Uses the same documented GUID-key mapping as
 * uasset_actor_metadata_resolve_wp_versions. Only keys whose GUID words are
 * enumerated by the specifications are resolved:
 * FFortniteMainBranchObjectVersion, FFortniteReleaseBranchCustomObjectVersion,
 * FReleaseObjectVersion, FEditorObjectVersion, FBlueprintsObjectVersion,
 * FCoreObjectVersion and WorldSettingVer. The
 * FFortniteSeasonBranchObjectVersion, FUE5ReleaseStreamObjectVersion,
 * FUE5MainStreamObjectVersion and FUE5SpecialProjectStreamObjectVersion GUID
 * keys are not enumerated, so those streams stay absent (has_* == 0) and
 * out_complete is normally 0 because this resolver alone cannot populate
 * three of the four descriptor-required streams. Duplicate keys are rejected
 * with UASSET_ERROR_MALFORMED_STRUCTURE. Outputs are unchanged on failure;
 * this function does not allocate.
 */
UASSET_API uasset_status uasset_package_resolve_world_partition_versions(
    const uasset_package* package, uasset_world_partition_versions* out_versions,
    uint8_t* out_complete, uasset_error* error);

/**
 * Reports whether the four descriptor-required gate streams are present.
 *
 * Sets out_complete to 1 only when fortnite_main, fortnite_season, ue5_release
 * and ue5_main presence flags are all nonzero. Does not allocate; outputs are
 * unchanged on failure.
 */
UASSET_API uasset_status uasset_world_partition_versions_is_complete(
    const uasset_world_partition_versions* versions, uint8_t* out_complete, uasset_error* error);

/** Read-side validation report for one ActorMetaData/ActorMetaDataClass tag pair. */
typedef struct uasset_actor_registry_metadata_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Total custom-version entries in the ActorMetaData container. */
    uint32_t version_count;
    /** Entries whose GUID key has a documented gate maximum. */
    uint32_t known_version_count;
    /** Entries whose GUID key has no documented gate ordinal. */
    uint32_t unknown_version_count;
    /** Known entries older than the documented maximum gate value. */
    uint32_t historical_gate_count;
    /** Byte length of the decoded descriptor payload. */
    uint64_t descriptor_size;
    /** Nonzero when ActorMetaDataClass tag text is non-empty. */
    uint8_t has_class_path;
    /** Nonzero when the descriptor payload is non-empty. */
    uint8_t has_descriptor_payload;
    /** Nonzero when the whole payload must be preserved opaque. */
    uint8_t opaque_required;
    /** Nonzero when descriptor class fields were decoded and compared. */
    uint8_t consistency_checked;
    /** Nonzero when ActorMetaDataClass matches descriptor BaseClass. */
    uint8_t class_path_matches_base_class;
    /** Nonzero when ActorMetaDataClass matches descriptor NativeClass. */
    uint8_t class_path_matches_native_class;
    /** Nonzero when descriptor BaseClass/NativeClass were available. */
    uint8_t has_descriptor_class_fields;
    /** Reserved padding; zero. */
    uint8_t reserved;
} uasset_actor_registry_metadata_validation;

/**
 * Validates ActorMetaData/ActorMetaDataClass tags for one registry object.
 *
 * Parses the tag pair, validates the Base64 custom-version container and
 * reports whether the descriptor payload must remain opaque. Duplicate keys,
 * negative known versions and newer-than-supported known versions fail closed.
 * Unknown keys or known entries older than documented maximum gates keep
 * opaque_required set and suppress descriptor decoding. When the supplied
 * gate struct has all four descriptor streams with valid values and the
 * version report has no unknown, missing or historical gates, the descriptor
 * class fields are decoded only to compare ActorMetaDataClass with
 * BaseClass/NativeClass; unresolved descriptor tails remain opaque and are
 * never guessed. Missing required streams, negative gate values, newer-than-
 * documented gates, duplicate keys and invalid Base64 fail closed. Outputs are
 * unchanged on error.
 */
UASSET_API uasset_status uasset_package_validate_actor_registry_metadata(
    const uasset_package* package, uint32_t object_index,
    const uasset_world_partition_versions* versions, uasset_actor_registry_metadata_validation* out,
    uasset_error* error);

/** Consistency report for one ActorMetaDataClass/ActorMetaData pair. */
typedef struct uasset_actor_metadata_consistency {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when ActorMetaDataClass tag text is non-empty. */
    uint8_t has_class_path;
    /** Nonzero when the descriptor payload decoded with the supplied gates. */
    uint8_t descriptor_decoded;
    /** Nonzero when the decoded descriptor carried BaseClass. */
    uint8_t has_descriptor_base_class;
    /** Nonzero when the decoded descriptor carried NativeClass. */
    uint8_t has_descriptor_native_class;
    /** Nonzero when ActorMetaDataClass matches descriptor BaseClass. */
    uint8_t class_matches_base_class;
    /** Nonzero when ActorMetaDataClass matches descriptor NativeClass. */
    uint8_t class_matches_native_class;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_actor_metadata_consistency;

/**
 * Checks ActorMetaDataClass against the decoded descriptor class fields.
 *
 * Uses the supplied complete World Partition gate versions. The descriptor
 * payload is decoded only when all four descriptor streams are present and
 * supported; otherwise descriptor_decoded stays 0. BaseClass/NativeClass are
 * not payload fields (spec 20.1 §3.1), so their presence flags stay 0 unless
 * a future payload branch supplies them. Outputs are unchanged on error.
 *
 * @param package Non-NULL package handle supplying byte order and names.
 * @param class_path Non-NULL ActorMetaDataClass tag text.
 * @param metadata Non-NULL parsed ActorMetaData handle.
 * @param versions Non-NULL explicit gate versions.
 * @param out Non-NULL consistency output.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_actor_metadata_check_consistency(
    const uasset_package* package, const char* class_path, const uasset_actor_metadata* metadata,
    const uasset_world_partition_versions* versions, uasset_actor_metadata_consistency* out,
    uasset_error* error);

/** Named FName or FTopLevelAssetPath reference components. */
typedef struct uasset_wp_asset_path_ref {
    /** Package-name FName (nonzero for FTopLevelAssetPath forms). */
    uasset_name_ref package_name;
    /** Asset/name FName. */
    uasset_name_ref asset_name;
    /** Nonzero when package_name is populated (FTopLevelAssetPath form). */
    uint8_t has_package_name;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_wp_asset_path_ref;

/** FSoftObjectPath direct-form components (names + UTF-8 subpath). */
typedef struct uasset_wp_soft_path_ref {
    /** Package-name FName. */
    uasset_name_ref package_name;
    /** Asset-name FName. */
    uasset_name_ref asset_name;
    /** Nonzero when the field was present. */
    uint8_t present;
    /** Nonzero when package_name is meaningful. */
    uint8_t has_package_name;
    /** Nonzero when asset_name is meaningful. */
    uint8_t has_asset_name;
    /** Reserved padding; zero. */
    uint8_t reserved;
} uasset_wp_soft_path_ref;

/** Decoded native FTransform value (Rotation FQuat, Translation, Scale3D). */
typedef struct uasset_wp_transform {
    /** Rotation quaternion X,Y,Z,W. */
    double rotation[4];
    /** Translation X,Y,Z. */
    double translation[3];
    /** Scale X,Y,Z. */
    double scale[3];
} uasset_wp_transform;

/** Decoded FWorldPartitionRelativeBounds record. */
typedef struct uasset_wp_relative_bounds {
    /** Bounds center X,Y,Z. */
    double center[3];
    /** Bounds rotation quaternion X,Y,Z,W. */
    double rotation[4];
    /** Bounds extents X,Y,Z. */
    double extents[3];
    /** Record bIsValid generic boolean. */
    uint8_t is_valid;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
} uasset_wp_relative_bounds;

/** Bounds representation selected by the stored gates. */
typedef enum uasset_wp_bounds_form {
    UASSET_WP_BOUNDS_NONE = 0,
    UASSET_WP_BOUNDS_VECTOR3F_LOCATION_EXTENT = 1,
    UASSET_WP_BOUNDS_VALIDITY_PLUS_VECTORS = 2,
    UASSET_WP_BOUNDS_FBOX_RUNTIME_EDITOR = 3,
    UASSET_WP_BOUNDS_RELATIVE_RUNTIME_EDITOR = 4
} uasset_wp_bounds_form;

/** Descriptor field where decoding stopped due to unspecified framing. */
typedef enum uasset_wp_stop_field {
    UASSET_WP_STOP_NONE = 0,
    UASSET_WP_STOP_PROPERTY_PAIRS_MAP = 1,
    UASSET_WP_STOP_COMPONENT_PAYLOADS = 2,
    UASSET_WP_STOP_UNKNOWN_TAIL = 3
} uasset_wp_stop_field;

/** Decoded World Partition actor descriptor fields. */
typedef struct uasset_wp_actor_descriptor_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when bIsDefaultActorDesc was read. */
    uint8_t has_default_actor_desc;
    /** Decoded bIsDefaultActorDesc. */
    uint8_t is_default_actor_desc;
    /** Nonzero when BaseClass was read. */
    uint8_t has_base_class;
    /** Nonzero when BaseClass uses FTopLevelAssetPath form. */
    uint8_t base_class_is_top_level_asset_path;
    /** Nonzero when NativeClass was read. */
    uint8_t has_native_class;
    /** Nonzero when NativeClass uses FTopLevelAssetPath form. */
    uint8_t native_class_is_top_level_asset_path;
    /** Nonzero when Guid was read. */
    uint8_t has_guid;
    /** Nonzero when a discarded pre-transient Guid was read. */
    uint8_t has_discarded_guid;
    /** BaseClass reference. */
    uasset_wp_asset_path_ref base_class;
    /** NativeClass reference. */
    uasset_wp_asset_path_ref native_class;
    /** Actor Guid words A..D. */
    uint32_t guid_words[4];
    /** Discarded pre-transient Guid words A..D. */
    uint32_t discarded_guid_words[4];
    /** Nonzero when a transform field was read. */
    uint8_t has_transform;
    /** Nonzero when the transform is relative (gate 177+). */
    uint8_t transform_is_relative;
    /** Nonzero when bIsSpatiallyLoaded was read. */
    uint8_t has_spatially_loaded;
    /** Nonzero when bIsSpatiallyLoaded uses legacy enum byte form. */
    uint8_t spatially_loaded_is_enum;
    /** Decoded spatially-loaded bool (or enum nonzero). */
    uint8_t spatially_loaded;
    /** Raw legacy enum byte when spatially_loaded_is_enum is nonzero. */
    uint8_t spatially_loaded_enum_raw;
    /** Nonzero when bActorIsEditorOnly was serialized (delta present). */
    uint8_t has_actor_is_editor_only;
    /** Decoded bActorIsEditorOnly. */
    uint8_t actor_is_editor_only;
    /** Nonzero when bActorIsRuntimeOnly was serialized (delta present). */
    uint8_t has_actor_is_runtime_only;
    /** Decoded bActorIsRuntimeOnly. */
    uint8_t actor_is_runtime_only;
    /** Nonzero when discarded bLevelBoundsRelevant was read. */
    uint8_t has_discarded_level_bounds_relevant;
    /** Decoded discarded bLevelBoundsRelevant. */
    uint8_t discarded_level_bounds_relevant;
    /** Nonzero when bIsUsingDataLayerAsset was serialized (delta present). */
    uint8_t has_uses_data_layer_asset;
    /** Decoded bIsUsingDataLayerAsset. */
    uint8_t uses_data_layer_asset;
    /** Nonzero when bActorIsHLODRelevant was serialized (delta present). */
    uint8_t has_hlod_relevant;
    /** Decoded bActorIsHLODRelevant. */
    uint8_t hlod_relevant;
    /** Nonzero when HLODLayer was present (delta present). */
    uint8_t has_hlod_layer;
    /** Nonzero when HLODLayer uses FSoftObjectPath form. */
    uint8_t hlod_layer_is_soft_path;
    /** Nonzero when ActorPackage was read (pre-archive-persistent). */
    uint8_t has_actor_package;
    /** Nonzero when ActorPath was read (pre-archive-persistent). */
    uint8_t has_actor_path;
    /** Nonzero when ActorPath uses FSoftObjectPath form. */
    uint8_t actor_path_is_soft_path;
    /** Nonzero when ActorLabel was serialized (delta present). */
    uint8_t has_actor_label;
    /** Nonzero when FolderPath was read. */
    uint8_t has_folder_path;
    /** Nonzero when ParentActor was read. */
    uint8_t has_parent_actor;
    /** Nonzero when absolute transform flags were read. */
    uint8_t has_absolute_flags;
    /** Decoded bAbsoluteLocation. */
    uint8_t absolute_location;
    /** Decoded bAbsoluteRotation. */
    uint8_t absolute_rotation;
    /** Decoded bAbsoluteScale. */
    uint8_t absolute_scale;
    /** Nonzero when FolderGuid was read. */
    uint8_t has_folder_guid;
    /** Nonzero when ContentBundleGuid field was present (delta present). */
    uint8_t has_content_bundle_guid;
    /** Nonzero when ContentBundleGuid is derived from package path (old gate). */
    uint8_t content_bundle_guid_derived;
    /** Nonzero when bActorIsMainWorldOnly was serialized (delta present). */
    uint8_t has_main_world_only;
    /** Decoded bActorIsMainWorldOnly. */
    uint8_t main_world_only;
    /** Nonzero when bActorIsListedInSceneOutliner was serialized (delta present). */
    uint8_t has_listed_in_scene_outliner;
    /** Decoded bActorIsListedInSceneOutliner. */
    uint8_t listed_in_scene_outliner;
    /** Nonzero when ExternalDataLayerAsset was present (delta present). */
    uint8_t has_external_data_layer_asset;
    /** RuntimeGrid deserialized (delta present). */
    uint8_t has_runtime_grid;
    /** Reserved padding; zero. */
    uint8_t reserved_pad[3];
    /** Bounds form (uasset_wp_bounds_form). */
    uint32_t bounds_form;
    /** RuntimeGrid FName. */
    uasset_name_ref runtime_grid;
    /** Relative/absolute ActorTransform value. */
    uasset_wp_transform transform;
    /** Older bounds location (VECTOR3F pair or validity form runtime bounds). */
    double bounds_runtime_location[3];
    /** Older bounds extent (VECTOR3F pair or validity form runtime bounds). */
    double bounds_runtime_extent[3];
    /** Older editor bounds (validity/FBox forms). */
    double bounds_editor_min[3];
    /** Older editor bounds max (FBox forms). */
    double bounds_editor_max[3];
    /** Nonzero when EditorBounds validity bool was read (InvalidBounds gate). */
    uint8_t has_editor_bounds_valid_flag;
    /** Editor bounds validity bool value. */
    uint8_t editor_bounds_valid;
    /** Runtime relative bounds record. */
    uasset_wp_relative_bounds bounds_runtime_relative;
    /** Editor relative bounds record. */
    uasset_wp_relative_bounds bounds_editor_relative;
    /** ActorPackage FName. */
    uasset_name_ref actor_package;
    /** ActorPath FName when actor_path_is_soft_path is clear. */
    uasset_name_ref actor_path_name;
    /** ActorPath soft object path components. */
    uasset_wp_soft_path_ref actor_path_soft;
    /** ActorLabel FName. */
    uasset_name_ref actor_label;
    /** HLODLayer FName when hlod_layer_is_soft_path is clear. */
    uasset_name_ref hlod_layer_name;
    /** HLODLayer soft object path components. */
    uasset_wp_soft_path_ref hlod_layer_soft;
    /** FolderPath FName. */
    uasset_name_ref folder_path;
    /** ParentActor Guid words A..D. */
    uint32_t parent_actor_words[4];
    /** FolderGuid words A..D. */
    uint32_t folder_guid_words[4];
    /** ContentBundleGuid words A..D. */
    uint32_t content_bundle_guid_words[4];
    /** ExternalDataLayerAsset soft object path components. */
    uasset_wp_soft_path_ref external_data_layer_asset;
    /** Number of References GUIDs. */
    uint32_t reference_count;
    /** Number of EditorOnlyReferences GUIDs. */
    uint32_t editor_only_reference_count;
    /** Number of delta Tags FNames. */
    uint32_t tag_count;
    /** Number of deprecated/discarded Layers FNames. */
    uint32_t deprecated_layer_count;
    /** Number of delta DataLayers FNames. */
    uint32_t data_layer_count;
    /** Number of component descriptor init entries. */
    uint32_t component_init_count;
    /** Number of bytes consumed through the decoded fields. */
    uint64_t consumed_offset;
    /** Offset where unspecified/opaque tail starts. */
    uint64_t opaque_tail_offset;
    /** Length of unspecified/opaque tail (0 when fully decoded). */
    uint64_t opaque_tail_size;
    /** Field where decoding stopped (uasset_wp_stop_field). */
    uint32_t stopped_at;
    /** Nonzero when component descriptor payload tail follows init data. */
    uint8_t has_component_payload_tail;
    /** Reserved padding; zero. */
    uint8_t reserved2[3];
} uasset_wp_actor_descriptor_info;

/** Opaque decoded World Partition actor descriptor (arrays/strings/tails). */
typedef struct uasset_wp_actor_descriptor uasset_wp_actor_descriptor;

/**
 * Decodes a full World Partition actor descriptor payload.
 *
 * Applies documented field order, delta framing (gate
 * WorldPartitionActorClassDescSerialize=88), and stored gate values from
 * versions. BaseClass/NativeClass are not payload fields (spec 20.1 §3.1);
 * those outputs stay unset and always report 0. When a field's framing is
 * unspecified (FPropertyPairsMap `Properties`) decoding stops with an exact
 * opaque tail and stopped_at field. Remaining trailing bytes are also
 * reported as opaque. Custom-version entries must have already been mapped
 * by the caller.
 *
 * @param package Non-NULL package handle.
 * @param data Pointer to descriptor payload bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param versions Non-NULL explicit mapped World Partition gate versions.
 * @param out_descriptor Required output receiving the owned descriptor on success.
 * @param out_consumed Required output receiving the exact bytes consumed.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_decode_world_partition_actor_descriptor(
    const uasset_package* package, const uint8_t* data, size_t size,
    const uasset_world_partition_versions* versions, uasset_wp_actor_descriptor** out_descriptor,
    size_t* out_consumed, uasset_error* error);

/** Copies fixed descriptor info. */
UASSET_API uasset_status
uasset_wp_actor_descriptor_get_info(const uasset_wp_actor_descriptor* descriptor,
                                    uasset_wp_actor_descriptor_info* out, uasset_error* error);

/** Copies one References GUID (8 words? four uint32) by index. */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_reference(
    const uasset_wp_actor_descriptor* descriptor, uint32_t index, uint32_t out_words[4],
    uasset_error* error);

/** Copies one EditorOnlyReferences GUID by index. */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_editor_only_reference(
    const uasset_wp_actor_descriptor* descriptor, uint32_t index, uint32_t out_words[4],
    uasset_error* error);

/** Copies one delta Tags FName reference by index. */
UASSET_API uasset_status
uasset_wp_actor_descriptor_get_tag(const uasset_wp_actor_descriptor* descriptor, uint32_t index,
                                   uasset_name_ref* out_name, uasset_error* error);

/** Copies one deprecated/discarded Layers FName reference by index. */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_deprecated_layer(
    const uasset_wp_actor_descriptor* descriptor, uint32_t index, uasset_name_ref* out_name,
    uasset_error* error);

/** Copies one delta DataLayers FName reference by index. */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_data_layer(
    const uasset_wp_actor_descriptor* descriptor, uint32_t index, uasset_name_ref* out_name,
    uasset_error* error);

/**
 * Copies one component descriptor init entry.
 */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_component_init(
    const uasset_wp_actor_descriptor* descriptor, uint32_t index, uasset_name_ref* out_type_package,
    uasset_name_ref* out_type_asset, uasset_name_ref* out_name, uasset_error* error);

/**
 * Copies the per-entry ComponentDesc BaseClass FTopLevelAssetPath.
 *
 * Component descriptors are serialized after all init entries; each entry
 * carries only BaseClass as an FTopLevelAssetPath.
 *
 * @param descriptor Non-NULL decoded actor descriptor handle.
 * @param index Zero-based component descriptor index.
 * @param out_base_class Non-NULL destination receiving the asset path; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_component_base_class(
    const uasset_wp_actor_descriptor* descriptor, uint32_t index,
    uasset_wp_asset_path_ref* out_base_class, uasset_error* error);

/** Copies one soft-path UTF-8 subpath for field 0=actor path 1=HLOD 2=external EDL. */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_soft_path_subpath(
    const uasset_wp_actor_descriptor* descriptor, uint32_t field, uasset_string* out_subpath,
    uasset_error* error);

/** Copies stop reason/diagnostic text for opaque tail. */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_tail_reason(
    const uasset_wp_actor_descriptor* descriptor, uasset_string* out_reason, uasset_error* error);

/** Borrows the opaque tail bytes inside the original handle-owned copy. */
UASSET_API uasset_status uasset_wp_actor_descriptor_get_opaque_tail(
    const uasset_wp_actor_descriptor* descriptor, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Releases a decoded descriptor. NULL is accepted. */
UASSET_API void uasset_wp_actor_descriptor_release(uasset_wp_actor_descriptor* descriptor);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_DESCRIPTOR_H */
