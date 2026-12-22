#ifndef LIBUASSET_LIBUASSET_WORLD_PARTITION_RUNTIME_H
#define LIBUASSET_LIBUASSET_WORLD_PARTITION_RUNTIME_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Decoded UWorldPartitionRuntimeCellData native prefix (DebugName FString). */
typedef struct lu_wp_cell_data_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** DebugName bytes/units consumed (before conversion). */
    uint64_t debug_name_length;
    /** Offset where the cell data tagged property stream begins. */
    uint64_t opaque_tail_offset;
} lu_wp_cell_data_info;

/**
 * Decodes UWorldPartitionRuntimeCellData::Serialize native prefix.
 *
 * Reads the leading DebugName FString; DebugName is returned separately as
 * UTF-8. Bounds, GridName, priority and hierarchical level are tagged
 * properties reachable through the generic tagged/property APIs.
 */
LU_API lu_status lu_wp_runtime_cell_data_decode(uint8_t swapped, const uint8_t* data,
                                                size_t size, lu_wp_cell_data_info* out,
                                                lu_string* out_debug_name, size_t* out_consumed,
                                                lu_error* error);

/** Opaque decoded FDataLayerInstanceNames record. */
typedef struct lu_wp_data_layer_names lu_wp_data_layer_names;

/**
 * Decodes FDataLayerInstanceNames: 4-byte generic bool + TArray<FName>.
 *
 * If has_names is false, the array is still read according to the documented
 * record shape (4-byte bool + array count + names). Names are raw FName refs.
 */
LU_API lu_status lu_wp_data_layer_names_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                               lu_wp_data_layer_names** out_names,
                                               size_t* out_consumed, lu_error* error);

/** Returns the 4-byte bool field stored in the record. */
LU_API lu_status lu_wp_data_layer_names_flag(const lu_wp_data_layer_names* names,
                                             uint8_t* out_flag, lu_error* error);

/** Returns the number of FName entries. */
LU_API uint32_t lu_wp_data_layer_names_count(const lu_wp_data_layer_names* names);

/** Copies one FName reference. */
LU_API lu_status lu_wp_data_layer_names_get(const lu_wp_data_layer_names* names, uint32_t index,
                                            lu_name_ref* out_name, lu_error* error);

/** Releases an FDataLayerInstanceNames handle. NULL is accepted. */
LU_API void lu_wp_data_layer_names_release(lu_wp_data_layer_names* names);

/** Decoded FWorldPartitionRuntimeCellObjectMapping fields. */
typedef struct lu_wp_cell_mapping_info {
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
    lu_name_ref package;
    /** Path FName. */
    lu_name_ref path;
    /** BaseClass names. */
    lu_name_ref base_class_package_name;
    /** BaseClass asset/name. */
    lu_name_ref base_class_name;
    /** NativeClass package name. */
    lu_name_ref native_class_package_name;
    /** NativeClass asset/name. */
    lu_name_ref native_class_name;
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
    lu_name_ref container_package;
    /** WorldPackage FName. */
    lu_name_ref world_package;
    /** ActorInstanceGuid words A..D. */
    uint32_t actor_instance_guid_words[4];
    /** LoadedPath FName. */
    lu_name_ref loaded_path;
    /** Offset where opaque PropertyOverrides tail starts. */
    uint64_t opaque_tail_offset;
    /** Length of opaque PropertyOverrides/trailing tail. */
    uint64_t opaque_tail_size;
} lu_wp_cell_mapping_info;

/**
 * Decodes one FWorldPartitionRuntimeCellObjectMapping record.
 *
 * Decodes the documented field order through bIsEditorOnly and the
 * PropertyOverrides array count. PropertyOverrides element layout is not
 * specified, so its remaining bytes are preserved opaque with exact offsets.
 * Package provides byte order, name validation and the FileVersionUE5 LWC
 * gate for transforms.
 */
LU_API lu_status lu_package_decode_wp_runtime_cell_object_mapping(
    const lu_package* package, const uint8_t* data, size_t size,
    lu_wp_cell_mapping_info* out_info, size_t* out_consumed, const uint8_t** out_opaque_data,
    size_t* out_opaque_size, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_WORLD_PARTITION_RUNTIME_H */
