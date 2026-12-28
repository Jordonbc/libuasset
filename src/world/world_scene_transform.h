// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "world/world_scene_semantics.h"
#include "world/world_semantic_constants.h"

struct uasset_external_schema_context;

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
    /** Stored AttachSocketName FName reference when socket_state is present. */
    NameRef socket_name{};
    /** Resolved AttachSocketName text when socket_state is present. */
    std::string socket_name_text;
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
    invalid_numerics = 11,
    /** Registered external package has no matching parent export. */
    parent_external_export_missing = 12,
    /** Registered external package has multiple matching parent exports. */
    parent_external_export_ambiguous = 13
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
 * Resolves one local scene component's offline world transform using the shared
 * reflected scene decoder, attachment traversal, and live-instance class proof.
 *
 * @param package Package to read.
 * @param start_export Requested local export index.
 * @param out Receives the resolution outcome on success.
 * @return Empty Status for COMPLETE or BLOCKED outcomes, or an error for
 * malformed data actually read, an unproved start class, or invalid arguments.
 */
Status resolve_scene_component_world_transform(const Package& package, std::uint32_t start_export,
                                               SceneTransformOutcome& out);

/**
 * Reads one scene component export into discrete transform and socket fields.
 *
 * @param package Package owning the export.
 * @param export_index Local export index to decode.
 * @param out Receives the decoded discrete fields on success.
 * @return Empty Status on success, or a malformed data error.
 */
Status read_scene_transform_node(const Package& package, std::uint32_t export_index,
                                 SceneTransformNode& out);

/** Validated caller boundary parent frame. */
struct SceneTransformBoundaryFrame {
    /** Canonical imported parent object path. */
    std::string parent_object_path;
    /** Parent world translation (X, Y, Z). */
    std::array<double, 3> translation{};
    /** Normalized Hamilton XYZW parent world rotation. */
    std::array<double, 4> rotation{0.0, 0.0, 0.0, 1.0};
    /** Parent world scale (X, Y, Z). */
    std::array<double, 3> scale{1.0, 1.0, 1.0};
};

/** Kind of one recorded transform provenance node. */
enum class SceneTransformNodeKind : std::uint32_t {
    /** Export in the local package. */
    local = 1,
    /** Export in a registered external package. */
    external = 2,
    /** Caller boundary parent frame. */
    caller_boundary = 3
};

/** Provenance of one transform chain node. */
struct SceneTransformProvenanceNode {
    /** Node kind. */
    SceneTransformNodeKind kind = SceneTransformNodeKind::local;
    /** Context package identity, or GWorldNoPackageId for a boundary node. */
    std::uint64_t package_id = GWorldNoPackageId;
    /** Borrowed internal package, or nullptr for a boundary node. */
    const Package* package = nullptr;
    /** Borrowed public package handle, or nullptr for a boundary node. */
    const void* handle = nullptr;
    /** Export index, or GWorldNoExport for a boundary node. */
    std::uint32_t export_index = GWorldNoExport;
    /** Package path spelling, or the matched boundary object path. */
    std::string path;
};

/** Complete context-aware world-transform result with provenance. */
struct SceneTransformExOutcome {
    /** Fixed transform outcome using the documented composition profile. */
    SceneTransformOutcome outcome;
    /** Recorded provenance nodes in start-to-root completion order. */
    std::vector<SceneTransformProvenanceNode> nodes;
    /** Blocker provenance node index, or UINT32_MAX when none. */
    std::uint32_t blocker_node_index = UINT32_MAX;
};

/**
 * Resolves one local scene component world transform with external context.
 *
 * @param package Package owning the starting export.
 * @param local_handle Borrowed public local package handle.
 * @param start_export Requested local export index.
 * @param context Optional borrowed external schema context.
 * @param boundary_frames Caller boundary frames applied at unresolved imports.
 * @param out Receives the context-aware outcome on success.
 * @return Empty Status for COMPLETE or BLOCKED outcomes, or a structured error.
 */
Status resolve_scene_component_world_transform_with_context(
    const Package& package, const void* local_handle, std::uint32_t start_export,
    const uasset_external_schema_context* context,
    const std::vector<SceneTransformBoundaryFrame>& boundary_frames, SceneTransformExOutcome& out);

} // namespace libuasset
