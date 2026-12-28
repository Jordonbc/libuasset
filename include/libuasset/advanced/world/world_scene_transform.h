// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_TRANSFORM_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_TRANSFORM_H

#include <libuasset/advanced/world/world_scene_components.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Sentinel used in blocker_export_index when the blocker is not tied to one
 * ancestor export in the resolved chain.
 */
#define UASSET_SCENE_TRANSFORM_NO_EXPORT UINT32_MAX

/** Resolution outcome for one scene component world-transform request. */
typedef enum uasset_scene_transform_state {
    /** A complete offline world TRS was reconstructed for the requested export. */
    UASSET_SCENE_TRANSFORM_COMPLETE = 1,
    /** Reconstruction stopped at a documented blocker; result arrays are zero. */
    UASSET_SCENE_TRANSFORM_BLOCKED = 2
} uasset_scene_transform_state;

/** Field/channel identity used to report which required local channel blocked. */
typedef enum uasset_scene_transform_field {
    /** No field blocked resolution. */
    UASSET_SCENE_TRANSFORM_FIELD_NONE = 0,
    /** AttachParent object reference. */
    UASSET_SCENE_TRANSFORM_FIELD_ATTACH_PARENT = 1,
    /** AttachSocketName FName. */
    UASSET_SCENE_TRANSFORM_FIELD_ATTACH_SOCKET_NAME = 2,
    /** bAbsoluteLocation flag. */
    UASSET_SCENE_TRANSFORM_FIELD_ABSOLUTE_LOCATION = 3,
    /** bAbsoluteRotation flag. */
    UASSET_SCENE_TRANSFORM_FIELD_ABSOLUTE_ROTATION = 4,
    /** bAbsoluteScale flag. */
    UASSET_SCENE_TRANSFORM_FIELD_ABSOLUTE_SCALE = 5,
    /** RelativeLocation vector. */
    UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_LOCATION = 6,
    /** RelativeRotation rotator or RelativeRotationQuat quaternion. */
    UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_ROTATION = 7,
    /** RelativeScale3D vector. */
    UASSET_SCENE_TRANSFORM_FIELD_RELATIVE_SCALE = 8
} uasset_scene_transform_field;

/**
 * Reason a world-transform reconstruction stopped before completion.
 *
 * Every blocker reports blocker_export_index as the export that caused it:
 * - FIELD_MISSING, INVALID_NUMERICS, UNSUPPORTED_COMPOSITION,
 *   ABSOLUTE_FLAG_ABSENT, SOCKET_UNKNOWN, CYCLE, and LIMIT report the export
 *   whose fields/topology were being evaluated (for CYCLE, the export whose
 *   AttachParent revisits an already visited export; for LIMIT, the deepest
 *   export at which the chain node bound was reached).
 * - PARENT_ABSENT, PARENT_SKIPPED, and PARENT_IMPORTED report the export whose
 *   AttachParent is absent, skipped, or imported.
 * - PARENT_UNPROVED reports the local parent target export whose class chain
 *   could not be proved to reach SceneComponent.
 */
typedef enum uasset_scene_transform_blocker {
    /** No blocker; used only when state is COMPLETE. */
    UASSET_SCENE_TRANSFORM_BLOCKER_NONE = 0,
    /** Required inherited channel has an absent AttachParent property tag. */
    UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_ABSENT = 1,
    /** Required inherited channel has a skipped AttachParent property tag. */
    UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_SKIPPED = 2,
    /** AttachParent references an imported external object. */
    UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_IMPORTED = 3,
    /** AttachParent target is not proved to be a local SceneComponent export. */
    UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_UNPROVED = 4,
    /** Socket is absent, skipped, or not the unnumbered name None when inheritance needs it. */
    UASSET_SCENE_TRANSFORM_BLOCKER_SOCKET_UNKNOWN = 5,
    /** Absent or skipped absolute flag on a non-null parent edge for a needed channel. */
    UASSET_SCENE_TRANSFORM_BLOCKER_ABSOLUTE_FLAG_ABSENT = 6,
    /** Attachment chain revisits an export. */
    UASSET_SCENE_TRANSFORM_BLOCKER_CYCLE = 7,
    /** Required local channel is absent or skipped. */
    UASSET_SCENE_TRANSFORM_BLOCKER_FIELD_MISSING = 8,
    /** Parent basis composition requires unsupported nonuniform, mirrored, or singular scale. */
    UASSET_SCENE_TRANSFORM_BLOCKER_UNSUPPORTED_COMPOSITION = 9,
    /** Attachment chain exceeds the maximum supported number of chain nodes. */
    UASSET_SCENE_TRANSFORM_BLOCKER_LIMIT = 10,
    /** A decoded local or derived numeric value is non-finite, overflowing, or a zero-norm
       quaternion. */
    UASSET_SCENE_TRANSFORM_BLOCKER_INVALID_NUMERICS = 11
} uasset_scene_transform_blocker;

/**
 * Offline reconstruction of one scene component's world TRS from reflected tags.
 *
 * This is an explicitly documented reconstruction model, not an engine-verified
 * runtime transform evaluation. Callers should read local_* as raw decoded
 * discrete values and world_* as the result of the documented composition
 * profile below.
 *
 * Profile:
 * - Local relative translation is (X, Y, Z); local relative scale is (X, Y, Z).
 * - Rotation representation matches uasset_scene_rotation_representation:
 *   1 means an FRotator3d-style (Pitch, Yaw, Roll) in degrees stored in
 *   local_rotation[0..2] with local_rotation[3] zero; 2 means a Hamilton XYZW
 *   quaternion stored in local_rotation[0..3]; 0 means no local rotation was
 *   decoded. world_rotation always holds the normalized Hamilton XYZW derived
 *   quaternion when COMPLETE.
 * - Rotator-to-quaternion convention (explicit, not engine-verified):
 *   q = qZ(+Yaw) * qY(-Pitch) * qX(-Roll), with angles converted degrees -> radians.
 * - Hamilton [x, y, z, w] composition for a parent frame P and child local L:
 *   world_translation = P.t + rotate(P.q, P.s * L.t)
 *   world_rotation    = normalize(P.q * L.q)
 *   world_scale       = P.s * L.s
 *   Quaternions are normalized in double precision before and after composition.
 * - Absolute flags override one channel's inheritance independently: explicit
 *   true uses the local channel directly in the root frame; explicit false
 *   inherits from the parent edge. An explicit null AttachParent is a root frame
 *   where absolute flags, socket, and parent class proof are not needed.
 * - Inherited basis composition requires positive uniform finite parent world
 *   scale (relative tolerance 1e-9 on pairwise differences); nonuniform,
 *   mirrored, singular, or non-finite parent scale blocks rotation/scale
 *   inheritance. Translation-only inheritance permits nonuniform parent scale
 *   when the full parent frame is determinable.
 * - AttachSocketName must be present as the unnumbered FName "None" whenever
 *   any channel is inherited; named sockets are not resolved offline.
 * - Parent traversal uses AttachParent only, bounded to 1024 chain nodes (the
 *   requested export plus at most 1023 ancestors); cycles on the dependency
 *   path are reported as BLOCKED with CYCLE rather than returning an error.
 *   No parent is inferred from AttachChildren, outer, or actor/root references.
 * - Non-null parent targets must be proved local SceneComponent exports;
 *   unresolved imported class chains are unproved, not class mismatches.
 * - All semantic gaps are reported as BLOCKED with the first blocker in
 *   root-to-target order. For each export on the chain the order is: required
 *   local channels (Translation, Rotation, Scale), parent edge existence and
 *   import classification, absolute flag presence, local parent class proof,
 *   socket name, cycle/depth limit, unsupported basis composition, and local
 *   then derived numeric validity. An explicit null parent is a root frame; an imported or
 *   absent/skipped parent with all three absolute flags explicitly true also
 *   yields the local root frame without needing the parent edge. Only invalid
 *   arguments, malformed data actually read, an out-of-range local AttachParent
 *   when inheritance is needed, and an unproved start export class produce an
 *   error status.
 *
 * Every field is written on UASSET_OK, including a BLOCKED outcome. A BLOCKED
 * outcome has state BLOCKED, a nonzero blocker, zeroed world_* arrays, and
 * has_world_transform zero; local_* arrays hold the requested export's decoded
 * relative values when available. On error the output is unchanged; error may
 * be NULL.
 */
typedef struct uasset_scene_component_world_transform_info {
    /** Size of this structure in bytes: zero or at least sizeof on input, set by the library. */
    uint32_t struct_size;
    /** uasset_scene_transform_state value. */
    uint32_t state;
    /** uasset_scene_transform_blocker value. */
    uint32_t blocker;
    /** Export index on the dependency path that caused the blocker, or NO_EXPORT. */
    uint32_t blocker_export_index;
    /** uasset_scene_transform_field identifying the blocking field, or NONE. */
    uint32_t blocker_field;
    /** Normalized Hamilton XYZW world rotation when COMPLETE; zero otherwise. */
    double world_rotation[4];
    /** World translation (X, Y, Z) when COMPLETE; zero otherwise. */
    double world_translation[3];
    /** World scale (X, Y, Z) when COMPLETE; zero otherwise. */
    double world_scale[3];
    /** Decoded local rotation: representation 1 stores Pitch,Yaw,Roll,0 in degrees;
     * representation 2 stores a Hamilton XYZW quaternion; zero when unavailable. */
    double local_rotation[4];
    /** Decoded local relative translation (X, Y, Z); zero when unavailable. */
    double local_translation[3];
    /** Decoded local relative scale (X, Y, Z); zero when unavailable. */
    double local_scale[3];
    /** uasset_scene_rotation_representation: 1 rotator degrees, 2 quaternion XYZW, 0 none. */
    uint8_t rotation_representation;
    /** Nonzero when state is COMPLETE, all world arrays are valid, and none are NaN/Inf. */
    uint8_t has_world_transform;
    /** Nonzero when local_rotation holds a quaternion (rotation_representation == 2). */
    uint8_t local_rotation_is_quaternion;
    /** Nonzero when local_rotation was decoded. */
    uint8_t has_local_rotation;
    /** Nonzero when local_translation was decoded. */
    uint8_t has_local_translation;
    /** Nonzero when local_scale was decoded. */
    uint8_t has_local_scale;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_scene_component_world_transform_info;

/**
 * Resolves one local SceneComponent export's offline world transform.
 *
 * The start export must be a proved local SceneComponent export; otherwise an
 * error is returned and out is unchanged. Reading a malformed property value
 * along the dependency path also returns an error. Semantic gaps in the
 * documented reflected profile produce UASSET_OK with state BLOCKED and a
 * deterministic first blocker: ancestors are checked root-to-target in order,
 * and each export checks local channels in Translation, Rotation, Scale order
 * before parent-edge/topology checks.
 *
 * @param package Package to read.
 * @param export_index Local export index of the scene component.
 * @param out Receives the fixed transform result on success; out->struct_size
 * must be zero or at least sizeof(uasset_scene_component_world_transform_info)
 * on input and is set to that size on success.
 * @param error Optional error output; may be NULL.
 * @return UASSET_OK for COMPLETE or BLOCKED results, or an error status with
 * out unchanged.
 */
UASSET_API uasset_status uasset_package_resolve_scene_component_world_transform(
    const uasset_package* package, uint32_t export_index,
    uasset_scene_component_world_transform_info* out, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_SCENE_TRANSFORM_H */
