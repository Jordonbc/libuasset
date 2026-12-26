#ifndef LIBUASSET_ADVANCED_WORLD_LEVEL_FIELDS_H
#define LIBUASSET_ADVANCED_WORLD_LEVEL_FIELDS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decoded UDataLayerInstance reflected fields.
 *
 * InitialRuntimeState is an enum property; the decoded stored name reference
 * and resolved text are exposed (numeric state is provided when stored as a
 * byte/integer property). InitialRuntimeStateOverrideCVarName is an FName.
 */
typedef struct uasset_data_layer_instance_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when InitialRuntimeState was present. */
    uint8_t has_initial_runtime_state;
    /** Nonzero when the state was stored as a numeric scalar. */
    uint8_t has_state_numeric;
    /** Numeric state when has_state_numeric is nonzero. */
    int64_t state_numeric;
    /** Stored FName/enum name reference when present. */
    uasset_name_ref initial_runtime_state_name;
    /** Nonzero when InitialRuntimeStateOverrideCVarName was present. */
    uint8_t has_override_cvar_name;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Override CVar FName reference. */
    uasset_name_ref override_cvar_name;
} uasset_data_layer_instance_info;

/**
 * Decodes UDataLayerInstance persistent fields from its tagged property stream.
 *
 * Outputs state_name_text and override_cvar_text receive owned UTF-8 resolved
 * names (empty when absent). Requires the export property frame to be
 * discoverable.
 */
UASSET_API uasset_status uasset_package_decode_data_layer_instance(
    const uasset_package* package, uint32_t export_index, uasset_data_layer_instance_info* out_info,
    uasset_string* out_state_name_text, uasset_string* out_override_cvar_text, uasset_error* error);

/** Opaque decoded AWorldDataLayers reflected fields. */
typedef struct uasset_world_data_layers_fields uasset_world_data_layers_fields;

/** Fixed summary of AWorldDataLayers fields. */
typedef struct uasset_world_data_layers_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when bUseExternalPackageDataLayerInstances was present. */
    uint8_t has_use_external_package;
    /** Decoded bUseExternalPackageDataLayerInstances. */
    uint8_t use_external_package;
    /** Nonzero when bAllowRuntimeDataLayerEditing was present. */
    uint8_t has_allow_runtime_editing;
    /** Decoded bAllowRuntimeDataLayerEditing. */
    uint8_t allow_runtime_editing;
    /** Nonzero when DataLayerInstances set was present. */
    uint8_t has_data_layer_instances;
    /** Number of DataLayerInstances set elements. */
    uint32_t data_layer_instance_count;
    /** Nonzero when RootExternalDataLayerInstance was present. */
    uint8_t has_root_external_data_layer;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** RootExternalDataLayerInstance package index. */
    int32_t root_external_data_layer_ref;
} uasset_world_data_layers_info;

/** Decodes AWorldDataLayers reflected fields. */
UASSET_API uasset_status uasset_package_decode_world_data_layers(const uasset_package* package,
                                                     uint32_t export_index,
                                                     uasset_world_data_layers_fields** out_fields,
                                                     uasset_error* error);

/** Copies fixed AWorldDataLayers summary. */
UASSET_API uasset_status uasset_world_data_layers_get_info(const uasset_world_data_layers_fields* fields,
                                               uasset_world_data_layers_info* out, uasset_error* error);

/** Copies one DataLayerInstances set object-reference package index. */
UASSET_API uasset_status uasset_world_data_layers_get_data_layer_instance(
    const uasset_world_data_layers_fields* fields, uint32_t index, int32_t* out_package_index,
    uasset_error* error);

/** Releases AWorldDataLayers handle. NULL is accepted. */
UASSET_API void uasset_world_data_layers_release(uasset_world_data_layers_fields* fields);

/** Opaque decoded ULevelStreaming reflected fields. */
typedef struct uasset_level_streaming_fields uasset_level_streaming_fields;

/** Fixed summary of ULevelStreaming fields. */
typedef struct uasset_level_streaming_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when PackageName_DEPRECATED was present. */
    uint8_t has_package_name_deprecated;
    /** Nonzero when PackageNameToLoad was present. */
    uint8_t has_package_name_to_load;
    /** Nonzero when WorldAsset soft path was present. */
    uint8_t has_world_asset;
    /** Nonzero when StreamingPriority was present. */
    uint8_t has_streaming_priority;
    /** Decoded StreamingPriority. */
    int32_t streaming_priority;
    /** Nonzero when LODPackageNames array was present. */
    uint8_t has_lod_package_names;
    /** Number of LODPackageNames entries. */
    uint32_t lod_package_count;
    /** Nonzero when LevelTransform was present. */
    uint8_t has_level_transform;
    /** Nonzero when LevelTransform components were decoded. */
    uint8_t level_transform_decoded;
    /** Nonzero when bClientOnlyVisible was present. */
    uint8_t has_client_only_visible;
    /** Decoded bClientOnlyVisible. */
    uint8_t client_only_visible;
    /** Nonzero when bShouldBeVisibleInEditor was present. */
    uint8_t has_should_be_visible_in_editor;
    /** Decoded bShouldBeVisibleInEditor. */
    uint8_t should_be_visible_in_editor;
    /** Nonzero when bShouldBeVisible was present. */
    uint8_t has_should_be_visible;
    /** Decoded bShouldBeVisible. */
    uint8_t should_be_visible;
    /** Nonzero when bShouldBeLoaded was present. */
    uint8_t has_should_be_loaded;
    /** Decoded bShouldBeLoaded. */
    uint8_t should_be_loaded;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** PackageName_DEPRECATED FName. */
    uasset_name_ref package_name_deprecated;
    /** PackageNameToLoad FName. */
    uasset_name_ref package_name_to_load;
    /** WorldAsset soft path package name. */
    uasset_name_ref world_asset_package_name;
    /** WorldAsset soft path asset name. */
    uasset_name_ref world_asset_asset_name;
    /** LevelTransform rotation quaternion X,Y,Z,W. */
    double level_rotation[4];
    /** LevelTransform translation X,Y,Z. */
    double level_translation[3];
    /** LevelTransform scale X,Y,Z. */
    double level_scale[3];
} uasset_level_streaming_info;

/** Decodes ULevelStreaming reflected fields from its tagged property stream. */
UASSET_API uasset_status uasset_package_decode_level_streaming(const uasset_package* package, uint32_t export_index,
                                                   uasset_level_streaming_fields** out_fields,
                                                   uasset_error* error);

/** Copies fixed ULevelStreaming summary. */
UASSET_API uasset_status uasset_level_streaming_get_info(const uasset_level_streaming_fields* fields,
                                             uasset_level_streaming_info* out, uasset_error* error);

/** Copies one LODPackageNames FName reference. */
UASSET_API uasset_status uasset_level_streaming_get_lod_name(const uasset_level_streaming_fields* fields,
                                                 uint32_t index, uasset_name_ref* out_name,
                                                 uasset_error* error);

/** Copies WorldAsset soft path sub-path text. */
UASSET_API uasset_status uasset_level_streaming_get_world_asset_subpath(const uasset_level_streaming_fields* fields,
                                                            uasset_string* out_subpath,
                                                            uasset_error* error);

/** Copies raw LevelTransform struct wire bytes when tagged decoding was unavailable. */
UASSET_API uasset_status uasset_level_streaming_get_transform_raw(const uasset_level_streaming_fields* fields,
                                                      const uint8_t** out_data, size_t* out_size,
                                                      uasset_error* error);

/** Releases ULevelStreaming handle. NULL is accepted. */
UASSET_API void uasset_level_streaming_release(uasset_level_streaming_fields* fields);

/** Decoded AWorldSettings reflected fields. */
typedef struct uasset_world_settings_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when WorldPartition was present. */
    uint8_t has_world_partition;
    /** WorldPartition object package index. */
    uint8_t reserved0;
    /** Nonzero when LevelInstancePivotOffset was present. */
    uint8_t has_level_instance_pivot_offset;
    /** Nonzero when pivot offset vector was decoded. */
    uint8_t pivot_offset_decoded;
    /** Nonzero when bEnableWorldComposition was present. */
    uint8_t has_enable_world_composition;
    /** Decoded bEnableWorldComposition. */
    uint8_t enable_world_composition;
    /** Nonzero when NavigationSystemConfig was present. */
    uint8_t has_navigation_system_config;
    /** Nonzero when WorldToMeters was present. */
    uint8_t has_world_to_meters;
    /** Nonzero when KillZ was present. */
    uint8_t has_kill_z;
    /** Nonzero when KillZDamageType was present. */
    uint8_t has_kill_z_damage_type;
    /** Nonzero when AISystemClass was present. */
    uint8_t has_ai_system_class;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** WorldPartition package index. */
    int32_t world_partition_ref;
    /** LevelInstancePivotOffset X,Y,Z. */
    double pivot_offset[3];
    /** NavigationSystemConfig package index. */
    int32_t navigation_system_config_ref;
    /** WorldToMeters value. */
    double world_to_meters;
    /** KillZ value. */
    double kill_z;
    /** KillZDamageType package index. */
    int32_t kill_z_damage_type_ref;
    /** AISystemClass package index. */
    int32_t ai_system_class_ref;
} uasset_world_settings_info;

/** Decodes AWorldSettings reflected fields and WorldSettingVer presence. */
UASSET_API uasset_status uasset_package_decode_world_settings(const uasset_package* package, uint32_t export_index,
                                                  uasset_world_settings_info* out_info,
                                                  uint8_t* out_world_setting_ver_found,
                                                  int32_t* out_world_setting_ver, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_LEVEL_FIELDS_H */
