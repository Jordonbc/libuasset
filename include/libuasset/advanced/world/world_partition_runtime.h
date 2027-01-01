// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_RUNTIME_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_RUNTIME_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Decoded UWorldPartitionRuntimeCellData native prefix (DebugName FString). */
typedef struct uasset_wp_cell_data_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** DebugName bytes/units consumed (before conversion). */
    uint64_t debug_name_length;
    /** Offset where the cell data tagged property stream begins. */
    uint64_t opaque_tail_offset;
} uasset_wp_cell_data_info;

/**
 * Decodes UWorldPartitionRuntimeCellData::Serialize native prefix.
 *
 * Reads the leading DebugName FString; DebugName is returned separately as
 * UTF-8. Bounds, GridName, priority and hierarchical level are tagged
 * properties reachable through the generic tagged/property APIs.
 */
UASSET_API uasset_status uasset_wp_runtime_cell_data_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_wp_cell_data_info* out,
    uasset_string* out_debug_name, size_t* out_consumed, uasset_error* error);

/**
 * Encodes the UWorldPartitionRuntimeCellData DebugName FString prefix.
 *
 * Only the native prefix is emitted; tagged properties (bounds, GridName,
 * priority, hierarchical level) follow at opaque_tail_offset and remain the
 * caller's responsibility. ANSI/UTF-16 and legacy empty FString forms are
 * preserved. Outputs remain unchanged on failure.
 */
UASSET_API uasset_status uasset_wp_runtime_cell_data_encode(uint8_t swapped,
                                                            const uasset_fstring_value* debug_name,
                                                            uint8_t** out_data, size_t* out_size,
                                                            uasset_error* error);

/** Opaque decoded FDataLayerInstanceNames record. */
typedef struct uasset_wp_data_layer_names uasset_wp_data_layer_names;

/**
 * Decodes FDataLayerInstanceNames: 4-byte generic bool + TArray<FName>.
 *
 * If has_names is false, the array is still read according to the documented
 * record shape (4-byte bool + array count + names). Names are raw FName refs.
 */
UASSET_API uasset_status uasset_wp_data_layer_names_decode(uint8_t swapped, const uint8_t* data,
                                                           size_t size,
                                                           uasset_wp_data_layer_names** out_names,
                                                           size_t* out_consumed,
                                                           uasset_error* error);

/** Returns the 4-byte bool field stored in the record. */
UASSET_API uasset_status uasset_wp_data_layer_names_flag(const uasset_wp_data_layer_names* names,
                                                         uint8_t* out_flag, uasset_error* error);

/** Returns the number of FName entries. */
UASSET_API uint32_t uasset_wp_data_layer_names_count(const uasset_wp_data_layer_names* names);

/** Copies one FName reference. */
UASSET_API uasset_status uasset_wp_data_layer_names_get(const uasset_wp_data_layer_names* names,
                                                        uint32_t index, uasset_name_ref* out_name,
                                                        uasset_error* error);

/** Releases an FDataLayerInstanceNames handle. NULL is accepted. */
UASSET_API void uasset_wp_data_layer_names_release(uasset_wp_data_layer_names* names);

/** Decoded FWorldPartitionRuntimeCellObjectMapping fields. */
typedef struct uasset_wp_cell_mapping_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when ContainerTransform was decoded. */
    uint8_t has_container_transform;
    /** Nonzero when EditorOnlyParentTransform was decoded. */
    uint8_t has_editor_only_parent_transform;
    /** Nonzero when bIsEditorOnly was decoded. */
    uint8_t has_is_editor_only;
    /** Decoded bIsEditorOnly. */
    uint8_t is_editor_only;
    /** Nonzero when PropertyOverrides count was decoded. */
    uint8_t has_property_overrides;
    /** Number of PropertyOverrides entries reported (framing opaque). */
    uint32_t property_override_count;
    /** Nonzero when base class uses FTopLevelAssetPath. */
    uint8_t base_class_is_top_level;
    /** Nonzero when native class uses FTopLevelAssetPath. */
    uint8_t native_class_is_top_level;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Package FName. */
    uasset_name_ref package;
    /** Path FName. */
    uasset_name_ref path;
    /** BaseClass names. */
    uasset_name_ref base_class_package_name;
    /** BaseClass asset/name. */
    uasset_name_ref base_class_name;
    /** NativeClass package name. */
    uasset_name_ref native_class_package_name;
    /** NativeClass asset/name. */
    uasset_name_ref native_class_name;
    /** ContainerID words A..D. */
    uint32_t container_id_words[4];
    /** ContainerTransform value. */
    double container_rotation[4];
    /** ContainerTransform translation. */
    double container_translation[3];
    /** ContainerTransform scale. */
    double container_scale[3];
    /** EditorOnlyParentTransform rotation. */
    double editor_parent_rotation[4];
    /** EditorOnlyParentTransform translation. */
    double editor_parent_translation[3];
    /** EditorOnlyParentTransform scale. */
    double editor_parent_scale[3];
    /** ContainerPackage FName. */
    uasset_name_ref container_package;
    /** WorldPackage FName. */
    uasset_name_ref world_package;
    /** ActorInstanceGuid words A..D. */
    uint32_t actor_instance_guid_words[4];
    /** LoadedPath FName. */
    uasset_name_ref loaded_path;
    /** Offset where opaque PropertyOverrides tail starts. */
    uint64_t opaque_tail_offset;
    /** Length of opaque PropertyOverrides/trailing tail. */
    uint64_t opaque_tail_size;
} uasset_wp_cell_mapping_info;

/**
 * Decodes one FWorldPartitionRuntimeCellObjectMapping tagged struct stream.
 *
 * The input is one nested UScriptStruct tagged property stream (no root
 * class-control byte, modern UE5 >= 1012 complete type-name tags, terminated
 * by None), not a flat native record. PropertyOverrides is decoded only for
 * its array count; its tagged elements and any bytes after the mapping's None
 * terminator are reported through the opaque tail. Package provides byte
 * order, name validation and the FileVersionUE5 LWC gate for transforms.
 * Legacy tags and cooked/filtered packages fail closed.
 *
 * @param package Non-NULL package handle.
 * @param data Pointer to tagged struct stream bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out_info Non-NULL destination receiving the decoded mapping fields.
 * @param out_consumed Required output receiving the exact bytes consumed.
 * @param out_opaque_data Receives the borrowed opaque tail pointer.
 * @param out_opaque_size Receives the opaque tail byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_decode_wp_runtime_cell_object_mapping(
    const uasset_package* package, const uint8_t* data, size_t size,
    uasset_wp_cell_mapping_info* out_info, size_t* out_consumed, const uint8_t** out_opaque_data,
    size_t* out_opaque_size, uasset_error* error);

/** One structured FWorldPartitionRuntimeCellPropertyOverride input. */
typedef struct uasset_wp_cell_property_override {
    /** Size of this structure in bytes, set to sizeof(uasset_wp_cell_property_override). */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** OwnerContainerID FGuid words A..D. */
    uint32_t owner_container_id_words[4];
    /** AssetPath FString; NULL means canonical empty. */
    const uasset_fstring_value* asset_path;
    /** PackageName FName reference. */
    uasset_name_ref package_name;
    /** ContainerPath FGuid array words (four uint32 words per entry). */
    const uint32_t* container_path_words;
    /** Number of FGuid words in container_path_words (count * 4). */
    size_t container_path_word_count;
} uasset_wp_cell_property_override;

/**
 * Caller-owned field values for FWorldPartitionRuntimeCellObjectMapping.
 *
 * All FName references index the package name table. Transform arrays contain
 * rotation[4], translation[3], scale[3] in FQuat/XYZ order; values are doubles
 * and converted to float when the package is pre-LWC. PropertyOverrides is a
 * tagged array: set property_overrides to structured entries and
 * property_override_count to the entry count. Opaque raw override bytes are
 * rejected because they cannot form a tagged struct stream.
 */
typedef struct uasset_wp_cell_mapping_encode_input {
    /** Size of this structure in bytes, or zero. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Package FName. */
    uasset_name_ref package;
    /** Path FName. */
    uasset_name_ref path;
    /** BaseClass top-level path package/asset FNames. */
    uasset_name_ref base_class_package_name;
    uasset_name_ref base_class_name;
    /** NativeClass top-level path package/asset FNames. */
    uasset_name_ref native_class_package_name;
    uasset_name_ref native_class_name;
    /** ContainerID words A..D. */
    uint32_t container_id_words[4];
    /** ContainerTransform rotation/translation/scale. */
    double container_rotation[4];
    double container_translation[3];
    double container_scale[3];
    /** EditorOnlyParentTransform rotation/translation/scale. */
    double editor_parent_rotation[4];
    double editor_parent_translation[3];
    double editor_parent_scale[3];
    /** ContainerPackage and WorldPackage FNames. */
    uasset_name_ref container_package;
    uasset_name_ref world_package;
    /** ActorInstanceGuid words A..D. */
    uint32_t actor_instance_guid_words[4];
    /** LoadedPath FName. */
    uasset_name_ref loaded_path;
    /** bIsEditorOnly. */
    uint8_t is_editor_only;
    /** Reserved padding; zero. */
    uint8_t reserved2[3];
    /** PropertyOverrides entry count matching property_overrides. */
    uint32_t property_override_count;
    /** Legacy opaque override bytes; must be NULL/0 for tagged encoding. */
    const uint8_t* opaque_override_bytes;
    size_t opaque_override_size;
    /** Structured PropertyOverrides entries (borrowed for the call). */
    const uasset_wp_cell_property_override* property_overrides;
} uasset_wp_cell_mapping_encode_input;

/**
 * Encodes FWorldPartitionRuntimeCellObjectMapping as a tagged struct stream.
 *
 * Emits the documented nested tagged property stream (no root class-control
 * byte, UE5 >= 1012 complete type-name tags, None terminator), including
 * structured PropertyOverrides elements. Uses package byte order, name
 * validation, required tag/type names in the package name table, and the LWC
 * transform width gate. Legacy tags, cooked/filtered packages and opaque
 * override bytes fail closed. Outputs remain unchanged on failure.
 *
 * @param package Non-NULL package handle.
 * @param input Non-NULL caller-owned mapping field values.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_encode_wp_runtime_cell_object_mapping(
    const uasset_package* package, const uasset_wp_cell_mapping_encode_input* input,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/** Decoded persisted UPROPERTY fields of one World Partition runtime cell. */
typedef struct uasset_wp_runtime_cell_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Nonzero when bIsAlwaysLoaded was present. */
    uint8_t has_is_always_loaded;
    /** Decoded bIsAlwaysLoaded. */
    uint8_t is_always_loaded;
    /** Nonzero when bIsSpatiallyLoaded was present. */
    uint8_t has_is_spatially_loaded;
    /** Decoded bIsSpatiallyLoaded. */
    uint8_t is_spatially_loaded;
    /** Nonzero when DataLayers was present. */
    uint8_t has_data_layers;
    /** Nonzero when bClientOnlyVisible was present. */
    uint8_t has_client_only_visible;
    /** Decoded bClientOnlyVisible. */
    uint8_t client_only_visible;
    /** Nonzero when bIsHLOD was present. */
    uint8_t has_is_hlod;
    /** Decoded bIsHLOD. */
    uint8_t is_hlod;
    /** Nonzero when bIsCustomHLODPlaceholderCell was present. */
    uint8_t has_is_custom_hlod_placeholder_cell;
    /** Decoded bIsCustomHLODPlaceholderCell. */
    uint8_t is_custom_hlod_placeholder_cell;
    /** Nonzero when bBlockOnSlowLoading was present. */
    uint8_t has_block_on_slow_loading;
    /** Decoded bBlockOnSlowLoading. */
    uint8_t block_on_slow_loading;
    /** Nonzero when ContentBundleID was present. */
    uint8_t has_content_bundle_id;
    /** Nonzero when CellDebugColor was present. */
    uint8_t has_cell_debug_color;
    /** Nonzero when CellGuid was present. */
    uint8_t has_cell_guid;
    /** Nonzero when SourceCellGuid was decoded under the active FMB 83 gate. */
    uint8_t has_source_cell_guid;
    /** Nonzero when SourceCellGuid was present regardless of gate state. */
    uint8_t has_source_cell_guid_property;
    /** Nonzero when the caller-supplied FMB gate is at least 83. */
    uint8_t source_cell_guid_gate_active;
    /** Reserved padding; zero. */
    uint8_t reserved2[2];
    /** FDataLayerInstanceNames 4-byte bool value when has_data_layers. */
    int32_t data_layers_flag;
    /** Number of FDataLayerInstanceNames FName entries. */
    uint32_t data_layers_name_count;
    /** Stored CellDebugColor wire byte size (layout not assumed). */
    uint64_t cell_debug_color_size;
    /** ContentBundleID FGuid words A..D. */
    uint32_t content_bundle_id_words[4];
    /** CellGuid FGuid words A..D. */
    uint32_t cell_guid_words[4];
    /** SourceCellGuid FGuid words A..D when decoded. */
    uint32_t source_cell_guid_words[4];
} uasset_wp_runtime_cell_info;

/** Opaque decoded World Partition runtime cell tagged properties. */
typedef struct uasset_wp_runtime_cell uasset_wp_runtime_cell;

/**
 * Decodes named spec 20.1 section 4.3 runtime cell UPROPERTY fields.
 *
 * Reads bIsAlwaysLoaded, bIsSpatiallyLoaded, DataLayers
 * (FDataLayerInstanceNames: 4-byte bool + TArray<FName>), bClientOnlyVisible,
 * bIsHLOD, bIsCustomHLODPlaceholderCell, bBlockOnSlowLoading, ContentBundleID
 * (FGuid), CellDebugColor (raw bytes, layout not guessed), CellGuid (FGuid)
 * and SourceCellGuid (FGuid gated by caller-supplied FMB version >= 83).
 * Missing properties succeed with has flags clear. The unnamed editor
 * external-data-layer asset property is not guessed. Outputs unchanged on
 * failure. Release success with uasset_wp_runtime_cell_release.
 */
UASSET_API uasset_status uasset_package_decode_world_partition_runtime_cell(
    const uasset_package* package, uint32_t export_index, uint8_t has_fortnite_main_version,
    int32_t fortnite_main_version, uasset_wp_runtime_cell** out_cell, uasset_error* error);

/** Copies the fixed runtime cell summary. */
UASSET_API uasset_status uasset_wp_runtime_cell_get_info(const uasset_wp_runtime_cell* cell,
                                                         uasset_wp_runtime_cell_info* out,
                                                         uasset_error* error);

/** Copies the DataLayers FDataLayerInstanceNames 4-byte bool value. */
UASSET_API uasset_status uasset_wp_runtime_cell_get_data_layers_flag(
    const uasset_wp_runtime_cell* cell, uint8_t* out_flag, uasset_error* error);

/** Returns the DataLayers FName count (0 for NULL). */
UASSET_API uint32_t uasset_wp_runtime_cell_data_layer_count(const uasset_wp_runtime_cell* cell);

/** Copies one DataLayers FName reference. Out unchanged on error. */
UASSET_API uasset_status uasset_wp_runtime_cell_get_data_layer(const uasset_wp_runtime_cell* cell,
                                                               uint32_t index,
                                                               uasset_name_ref* out_name,
                                                               uasset_error* error);

/** Borrows the raw CellDebugColor wire bytes until the handle is released. */
UASSET_API uasset_status uasset_wp_runtime_cell_get_debug_color_raw(
    const uasset_wp_runtime_cell* cell, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Releases a runtime cell handle. NULL is accepted. */
UASSET_API void uasset_wp_runtime_cell_release(uasset_wp_runtime_cell* cell);

/** Decoded typed spatial-hash grid configuration fields. */
typedef struct uasset_wp_spatial_hash_grid_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of unclassified top-level tagged properties preserved opaque. */
    uint32_t unknown_property_count;
    /** Total declared value bytes of unclassified top-level properties. */
    uint64_t unknown_value_size;
    /** Nonzero when GridName was present. */
    uint8_t has_grid_name;
    /** Nonzero when CellSize was present. */
    uint8_t has_cell_size;
    /** Nonzero when LoadingRange was present. */
    uint8_t has_loading_range;
    /** Nonzero when bBlockOnSlowStreaming was present. */
    uint8_t has_block_on_slow_streaming;
    /** Nonzero when FUE5MainStream WorldPartitionRuntimeSpatialHashCVarOverrides >= 104. */
    uint8_t cvar_overrides_gate_active;
    /** Nonzero when GridName was stored as an FName/Enum value. */
    uint8_t grid_name_is_name;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** GridName FName reference. */
    uasset_name_ref grid_name;
    /** CellSize int32 value. */
    int32_t cell_size;
    /** LoadingRange numeric value (stored float precision). */
    double loading_range;
    /** Decoded bBlockOnSlowStreaming. */
    uint8_t block_on_slow_streaming;
    /** Reserved padding; zero. */
    uint8_t reserved2[7];
} uasset_wp_spatial_hash_grid_info;

/**
 * Decodes named tagged fields of a spatial-hash grid configuration.
 *
 * Reads GridName (FName), CellSize (int32), LoadingRange (float) and
 * bBlockOnSlowStreaming (bool). The caller supplies presence/value for the
 * FUE5MainStream WorldPartitionRuntimeSpatialHashCVarOverrides=104 gate; the
 * gate only affects load-time transient default reset and is reported, while
 * tagged fields decode identically. Unnamed priority/HLOD option fields are
 * not guessed; their count and total value bytes are reported as preserved
 * unknown tagged data. Outputs unchanged on failure.
 */
UASSET_API uasset_status uasset_package_decode_world_partition_spatial_hash_grid(
    const uasset_package* package, uint32_t export_index, uint8_t has_fortnite_main_version,
    int32_t fortnite_main_version, uasset_wp_spatial_hash_grid_info* out, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_RUNTIME_H */
