// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_COMPONENTS_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_COMPONENTS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Stored presence state of one reflected scene component field.
 *
 * ABSENT means no matching top-level tagged property was present, PRESENT
 * means the value was decoded from its authoritative tagged property, and
 * SKIPPED means a matching tag carried the SkipSerialize flag and no value
 * bytes. Skipped and absent fields never carry fabricated values.
 */
typedef enum uasset_scene_field_state {
    UASSET_SCENE_FIELD_ABSENT = 0,
    UASSET_SCENE_FIELD_PRESENT = 1,
    UASSET_SCENE_FIELD_SKIPPED = 2
} uasset_scene_field_state;

/** Representation of a decoded RelativeRotation struct. */
typedef enum uasset_scene_rotation_representation {
    UASSET_SCENE_ROTATION_NONE = 0,
    UASSET_SCENE_ROTATION_ROTATOR = 1,
    UASSET_SCENE_ROTATION_QUATERNION = 2
} uasset_scene_rotation_representation;

/**
 * Fixed decoded summary of the documented reflected scene component profile.
 *
 * The profile covers AttachParent (ObjectProperty), AttachSocketName
 * (NameProperty), RelativeLocation (Vector), RelativeRotation (Rotator or
 * Quat), RelativeScale3D (Vector), bAbsoluteLocation, bAbsoluteRotation and
 * bAbsoluteScale (BoolProperty), and AttachChildren
 * (ArrayProperty of ObjectProperty). Every field has its own presence state;
 * flag values and numeric slots are meaningful only when the corresponding
 * field is PRESENT and its decoded flag is nonzero.
 *
 * attach_parent_ref_kind uses uasset_reference_kind values. has_attach_parent_ref
 * is nonzero only when AttachParent is PRESENT; a stored null reference reports
 * UASSET_REFERENCE_NULL with ref zero. is_socket_name_none is nonzero only when
 * AttachSocketName is PRESENT and stores the unnumbered FName "None" (name index
 * resolving to "None" and number zero); a numbered "None" is not treated as None.
 *
 * For RelativeRotation, rotation_representation is ROTATOR when the stored
 * struct is Rotator/Rotator3d/Rotator3f with rotation[0..2] holding
 * Pitch, Yaw, Roll, or QUATERNION when the stored struct is
 * Quat/Quat4d/Quat4f with rotation[0..3] holding X, Y, Z, W. Relative vectors
 * use location[0..2] and scale[0..2] for X, Y, Z.
 */
typedef struct uasset_scene_component_fields_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Presence state of AttachParent. */
    uint32_t attach_parent_state;
    /** Presence state of AttachSocketName. */
    uint32_t attach_socket_name_state;
    /** Presence state of RelativeLocation. */
    uint32_t relative_location_state;
    /** Presence state of RelativeRotation. */
    uint32_t relative_rotation_state;
    /** Presence state of RelativeScale3D. */
    uint32_t relative_scale3d_state;
    /** Presence state of bAbsoluteLocation. */
    uint32_t absolute_location_state;
    /** Presence state of bAbsoluteRotation. */
    uint32_t absolute_rotation_state;
    /** Presence state of bAbsoluteScale. */
    uint32_t absolute_scale_state;
    /** Presence state of AttachChildren. */
    uint32_t attach_children_state;
    /** Representation of RelativeRotation (uasset_scene_rotation_representation). */
    uint32_t rotation_representation;
    /** Number of stored AttachChildren object references. */
    uint32_t attach_child_count;
    /** Stored AttachParent package index, or zero when absent/skipped/null. */
    int32_t attach_parent_ref;
    /** Classified AttachParent reference kind (uasset_reference_kind). */
    uint32_t attach_parent_ref_kind;
    /** Nonzero when AttachParent was present and its ref kind is classified. */
    uint8_t has_attach_parent_ref;
    /** Nonzero when RelativeLocation was decoded. */
    uint8_t relative_location_decoded;
    /** Nonzero when RelativeRotation was decoded. */
    uint8_t relative_rotation_decoded;
    /** Nonzero when RelativeScale3D was decoded. */
    uint8_t relative_scale3d_decoded;
    /** Nonzero when AttachSocketName stores unnumbered "None". */
    uint8_t is_socket_name_none;
    /** Decoded bAbsoluteLocation when absolute_location_decoded is set. */
    uint8_t absolute_location_value;
    /** Decoded bAbsoluteRotation when absolute_rotation_decoded is set. */
    uint8_t absolute_rotation_value;
    /** Decoded bAbsoluteScale when absolute_scale_decoded is set. */
    uint8_t absolute_scale_value;
    /** Nonzero when AttachChildren was decoded. */
    uint8_t attach_children_decoded;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Stored AttachSocketName FName reference. */
    uasset_name_ref attach_socket_name;
    /** RelativeLocation X, Y, Z. */
    double relative_location[3];
    /** RelativeScale3D X, Y, Z. */
    double relative_scale3d[3];
    /** RelativeRotation Pitch/Yaw/Roll or quaternion X/Y/Z/W. */
    double relative_rotation[4];
} uasset_scene_component_fields_info;

/** Opaque decoded reflected scene component fields (owns AttachChildren refs). */
typedef struct uasset_scene_component_fields uasset_scene_component_fields;

/**
 * Decodes the documented reflected scene component field profile.
 *
 * This is a documented reflected scene profile, not a stock-engine verified
 * schema: only the named fields above are read from the authoritative top-level
 * tagged property frame, and unknown or native field layouts fail closed
 * rather than being guessed or default-filled. Duplicate, array-indexed,
 * unknown-flag, binary/native, overridable, or nonstandard type-tree tags fail,
 * as do invalid object references, missing struct axes, and extra value bytes.
 * Missing and SkipSerialize fields succeed with their state set accordingly
 * and their value slots cleared. Outputs are unchanged on failure. Release
 * success with uasset_scene_component_fields_release.
 *
 * @param package Source package.
 * @param export_index Index of the export whose tagged frame is read.
 * @param out Receives the newly allocated handle on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_package_decode_scene_component_fields(
    const uasset_package* package, uint32_t export_index, uasset_scene_component_fields** out,
    uasset_error* error);

/**
 * Copies the fixed decoded scene component fields summary.
 *
 * @param fields Decoded scene component handle.
 * @param out Destination summary; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_component_fields_get_info(
    const uasset_scene_component_fields* fields, uasset_scene_component_fields_info* out,
    uasset_error* error);

/**
 * Copies one stored AttachChildren package index in array order.
 *
 * @param fields Decoded scene component handle.
 * @param index Zero-based AttachChildren element index.
 * @param out_ref Receives the raw package index; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK or a classified failure status.
 */
UASSET_API uasset_status uasset_scene_component_fields_get_attach_child(
    const uasset_scene_component_fields* fields, uint32_t index, int32_t* out_ref,
    uasset_error* error);

/**
 * Releases a decoded scene component fields handle. NULL is accepted.
 *
 * @param fields Handle to release, or NULL.
 */
UASSET_API void uasset_scene_component_fields_release(uasset_scene_component_fields* fields);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_COMPONENTS_H */
