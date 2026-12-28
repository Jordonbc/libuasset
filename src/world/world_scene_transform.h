// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <functional>

#include "core/error.h"
#include "package/package.h"
#include "world/world_scene_semantics.h"

namespace libuasset {

/** Local rotation storage representation decoded from scene component fields. */
enum class SceneTransformRotationKind : std::uint8_t {
    /** FRotator3d-style Pitch, Yaw, Roll in degrees. */
    rotator = 0,
    /** Hamilton XYZW quaternion. */
    quaternion = 1
};

/** Discrete local scene component fields required for world-transform composition. */
struct SceneTransformNode {
    /** Storage state of AttachParent. */
    SceneFieldState parent_state = SceneFieldState::absent;
    /** Storage state of AttachSocketName. */
    SceneFieldState socket_state = SceneFieldState::absent;
    /** Storage state of bAbsoluteLocation. */
    SceneFieldState absolute_location_state = SceneFieldState::absent;
    /** Storage state of bAbsoluteRotation. */
    SceneFieldState absolute_rotation_state = SceneFieldState::absent;
    /** Storage state of bAbsoluteScale. */
    SceneFieldState absolute_scale_state = SceneFieldState::absent;
    /** Storage state of RelativeLocation. */
    SceneFieldState location_state = SceneFieldState::absent;
    /** Storage state of RelativeRotation or RelativeRotationQuat. */
    SceneFieldState rotation_state = SceneFieldState::absent;
    /** Storage state of RelativeScale3D. */
    SceneFieldState scale_state = SceneFieldState::absent;
    /** Stored AttachParent signed package index when parent_state is present. */
    std::int32_t parent_ref = 0;
    /** True when AttachSocketName is the unnumbered FName "None". */
    bool socket_is_none = false;
    /** Decoded bAbsoluteLocation value. */
    bool absolute_location = false;
    /** Decoded bAbsoluteRotation value. */
    bool absolute_rotation = false;
    /** Decoded bAbsoluteScale value. */
    bool absolute_scale = false;
    /** Decoded local relative translation (X, Y, Z). */
    std::array<double, 3> local_location{};
    /** Decoded local relative scale (X, Y, Z). */
    std::array<double, 3> local_scale{};
    /** Decoded local rotation: Pitch,Yaw,Roll degrees, or Hamilton X,Y,Z,W. */
    std::array<double, 4> local_rotation{};
    /** Rotation representation of local_rotation. */
    SceneTransformRotationKind rotation_kind = SceneTransformRotationKind::rotator;
    /** True when local_rotation was decoded. */
    bool has_local_rotation = false;
    /** True when local_location was decoded. */
    bool has_local_location = false;
    /** True when local_scale was decoded. */
    bool has_local_scale = false;
};

/** Outcome states of offline world-transform resolution. */
enum class SceneTransformState : std::uint8_t {
    /** World TRS reconstruction completed. */
    complete = 1,
    /** Reconstruction stopped at a documented blocker. */
    blocked = 2
};

/** Deterministic blocker reasons for offline world-transform resolution. */
enum class SceneTransformBlocker : std::uint8_t {
    /** No blocker. */
    none = 0,
    /** Missing AttachParent tag. */
    parent_absent = 1,
    /** Skipped AttachParent tag. */
    parent_skipped = 2,
    /** AttachParent references an imported object. */
    parent_imported = 3,
    /** Local parent target is not a proved local SceneComponent export. */
    parent_unproved = 4,
    /** Socket is absent, skipped, or not the unnumbered name None. */
    socket_unknown = 5,
    /** Absent or skipped absolute flag on a non-null parent edge. */
    absolute_flag_absent = 6,
    /** Attachment chain revisits an export. */
    cycle = 7,
    /** Required local channel is absent or skipped. */
    field_missing = 8,
    /** Parent basis composition requires unsupported scale. */
    unsupported_composition = 9,
    /** Attachment chain exceeds the supported depth. */
    limit = 10,
    /** A decoded or derived numeric value is invalid. */
    invalid_numerics = 11
};

/** Channel or field identity reported with a blocker. */
enum class SceneTransformField : std::uint8_t {
    /** No blocking field. */
    none = 0,
    /** AttachParent. */
    attach_parent = 1,
    /** AttachSocketName. */
    attach_socket_name = 2,
    /** bAbsoluteLocation. */
    absolute_location = 3,
    /** bAbsoluteRotation. */
    absolute_rotation = 4,
    /** bAbsoluteScale. */
    absolute_scale = 5,
    /** RelativeLocation. */
    relative_location = 6,
    /** RelativeRotation. */
    relative_rotation = 7,
    /** RelativeScale3D. */
    relative_scale = 8
};

/** Complete result of offline world-transform resolution. */
struct SceneTransformOutcome {
    /** Resolution state. */
    SceneTransformState state = SceneTransformState::blocked;
    /** First blocker in deterministic evaluation order. */
    SceneTransformBlocker blocker = SceneTransformBlocker::none;
    /** Export index on the dependency path that caused the blocker, or UINT32_MAX. */
    std::uint32_t blocker_export_index = UINT32_MAX;
    /** Field that caused the blocker. */
    SceneTransformField blocker_field = SceneTransformField::none;
    /** Normalized Hamilton XYZW world rotation when complete. */
    std::array<double, 4> world_rotation{};
    /** World translation (X, Y, Z) when complete. */
    std::array<double, 3> world_translation{};
    /** World scale (X, Y, Z) when complete. */
    std::array<double, 3> world_scale{};
    /** Requested export's decoded local rotation. */
    std::array<double, 4> local_rotation{};
    /** Requested export's decoded local translation. */
    std::array<double, 3> local_translation{};
    /** Requested export's decoded local scale. */
    std::array<double, 3> local_scale{};
    /** Requested export's local rotation representation. */
    SceneTransformRotationKind rotation_kind = SceneTransformRotationKind::rotator;
    /** True when the requested export's local rotation was decoded. */
    bool has_local_rotation = false;
    /** True when the requested export's local translation was decoded. */
    bool has_local_location = false;
    /** True when the requested export's local scale was decoded. */
    bool has_local_scale = false;
};

/**
 * Reads discrete scene component fields for one export along the attachment chain.
 *
 * @param package Package owning the export.
 * @param export_index Local export index to decode.
 * @param out Receives the decoded discrete fields on success.
 * @return Empty Status on success, or a malformed data/allocation error.
 */
using SceneTransformNodeReader =
    std::function<Status(const Package&, std::uint32_t, SceneTransformNode&)>;

/**
 * Proves that one class reference resolves to a local SceneComponent hierarchy.
 *
 * @param package Package owning the class reference.
 * @param class_ref Stored class reference of an export.
 * @return True when the class chain is fully resolvable and reaches SceneComponent.
 */
using SceneTransformClassProver = std::function<bool(const Package&, std::int32_t)>;

/**
 * Resolves one local scene component's offline world transform from discrete fields.
 *
 * @param package Package to read.
 * @param start_export Requested local export index.
 * @param reader Decoder supplying discrete scene component fields.
 * @param prover Class hierarchy proof for local SceneComponent exports.
 * @param out Receives the resolution outcome on success.
 * @return Empty Status for COMPLETE or BLOCKED outcomes, or an error for
 * malformed data actually read, an unproved start class, or invalid arguments.
 */
Status resolve_scene_component_world_transform(const Package& package, std::uint32_t start_export,
                                               const SceneTransformNodeReader& reader,
                                               const SceneTransformClassProver& prover,
                                               SceneTransformOutcome& out);

/**
 * Resolves one local scene component's offline world transform using the shared
 * reflected scene decoder and class proof walk.
 *
 * @param package Package to read.
 * @param start_export Requested local export index.
 * @param out Receives the resolution outcome on success.
 * @return Empty Status for COMPLETE or BLOCKED outcomes, or an error for
 * malformed data actually read, an unproved start class, or invalid arguments.
 */
Status resolve_scene_component_world_transform(const Package& package, std::uint32_t start_export,
                                               SceneTransformOutcome& out);

} // namespace libuasset
