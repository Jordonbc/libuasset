// SPDX-License-Identifier: MPL-2.0

#include "world/world_scene_transform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/world_scene_semantics.h"

namespace libuasset {
namespace {

using Quat = std::array<double, 4>;
using Vec3 = std::array<double, 3>;

constexpr const char* GSection = "world-scene-transform";
constexpr const char* GSceneComponentClassPath = "/Script/Engine.SceneComponent";
constexpr std::uint32_t GMaxTransformDepth = 1024U;
constexpr double GUniformScaleRelativeTolerance = 1e-9;
constexpr double GDegreesToRadians = 3.14159265358979323846 / 180.0;

enum class Channel : std::uint8_t { translation = 0, rotation = 1, scale = 2 };

struct Frame {
    Vec3 translation{};
    Quat rotation{0.0, 0.0, 0.0, 1.0};
    Vec3 scale{1.0, 1.0, 1.0};
    bool complete = false;
};

struct ChainNode {
    std::uint32_t export_index = 0U;
    SceneTransformNode fields{};
    bool cycle_detected = false;
    bool limit_detected = false;
};

enum class ParentEdgeKind : std::uint8_t { null_root, absent, skipped, imported, local, invalid };

struct ParentEdge {
    ParentEdgeKind kind = ParentEdgeKind::absent;
    std::uint32_t export_index = 0U;
};

bool is_finite(const Vec3& value) noexcept {
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

bool is_finite(const Quat& value) noexcept {
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]) &&
           std::isfinite(value[3]);
}

/** Normalizes a Hamilton XYZW quaternion with overflow-safe scaling. */
bool normalize_quat(const Quat& input, Quat& out) noexcept {
    if (!is_finite(input)) {
        return false;
    }
    double largest = 0.0;
    for (double component : input) {
        largest = std::max(largest, std::abs(component));
    }
    if (largest == 0.0 || !std::isfinite(largest)) {
        return false;
    }
    Quat scaled{};
    for (std::size_t index = 0U; index < 4U; ++index) {
        scaled[index] = input[index] / largest;
    }
    const double norm = std::sqrt(scaled[0] * scaled[0] + scaled[1] * scaled[1] +
                                  scaled[2] * scaled[2] + scaled[3] * scaled[3]);
    if (!(norm > 0.0) || !std::isfinite(norm)) {
        return false;
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        out[index] = scaled[index] / norm;
    }
    return is_finite(out);
}

/** Builds a Hamilton XYZW quaternion for a half-angle rotation about one axis. */
Quat axis_half_quat(std::size_t axis, double half_angle_radians) noexcept {
    Quat result{0.0, 0.0, 0.0, std::cos(half_angle_radians)};
    result[axis] = std::sin(half_angle_radians);
    return result;
}

Quat multiply_quat(const Quat& lhs, const Quat& rhs) noexcept {
    return {lhs[3] * rhs[0] + lhs[0] * rhs[3] + lhs[1] * rhs[2] - lhs[2] * rhs[1],
            lhs[3] * rhs[1] - lhs[0] * rhs[2] + lhs[1] * rhs[3] + lhs[2] * rhs[0],
            lhs[3] * rhs[2] + lhs[0] * rhs[1] - lhs[1] * rhs[0] + lhs[2] * rhs[3],
            lhs[3] * rhs[3] - lhs[0] * rhs[0] - lhs[1] * rhs[1] - lhs[2] * rhs[2]};
}

/** Active rotation of v by a normalized Hamilton quaternion q. */
Vec3 rotate_vector(const Quat& q, const Vec3& v) noexcept {
    const Vec3 qv{q[0], q[1], q[2]};
    const Vec3 cross1{qv[1] * v[2] - qv[2] * v[1], qv[2] * v[0] - qv[0] * v[2],
                      qv[0] * v[1] - qv[1] * v[0]};
    const Vec3 twice_cross1{2.0 * cross1[0], 2.0 * cross1[1], 2.0 * cross1[2]};
    const Vec3 cross2{qv[1] * twice_cross1[2] - qv[2] * twice_cross1[1],
                      qv[2] * twice_cross1[0] - qv[0] * twice_cross1[2],
                      qv[0] * twice_cross1[1] - qv[1] * twice_cross1[0]};
    return {v[0] + q[3] * twice_cross1[0] + cross2[0], v[1] + q[3] * twice_cross1[1] + cross2[1],
            v[2] + q[3] * twice_cross1[2] + cross2[2]};
}

/**
 * Documented rotator-to-quaternion convention:
 * q = qZ(+Yaw) * qY(-Pitch) * qX(-Roll), degrees converted to radians.
 * This is an explicit offline profile, not an engine-verified runtime formula.
 */
bool rotator_to_quat(const Vec3& pitch_yaw_roll_deg, Quat& out) noexcept {
    const double pitch = pitch_yaw_roll_deg[0] * GDegreesToRadians;
    const double yaw = pitch_yaw_roll_deg[1] * GDegreesToRadians;
    const double roll = pitch_yaw_roll_deg[2] * GDegreesToRadians;
    if (!std::isfinite(pitch) || !std::isfinite(yaw) || !std::isfinite(roll)) {
        return false;
    }
    const Quat qz = axis_half_quat(2U, yaw * 0.5);
    const Quat qy = axis_half_quat(1U, -pitch * 0.5);
    const Quat qx = axis_half_quat(0U, -roll * 0.5);
    const Quat composed = multiply_quat(multiply_quat(qz, qy), qx);
    return normalize_quat(composed, out);
}

bool local_rotation_quat(const SceneTransformNode& node, Quat& out) noexcept {
    if (node.rotation_kind == SceneTransformRotationKind::quaternion) {
        return normalize_quat(node.local_rotation, out);
    }
    const Vec3 degrees{node.local_rotation[0], node.local_rotation[1], node.local_rotation[2]};
    return rotator_to_quat(degrees, out);
}

bool uniform_positive_scale(const Vec3& scale) noexcept {
    if (!is_finite(scale) || scale[0] <= 0.0 || scale[1] <= 0.0 || scale[2] <= 0.0) {
        return false;
    }
    const double largest = std::max({scale[0], scale[1], scale[2]});
    const double tolerance = GUniformScaleRelativeTolerance * largest;
    return std::abs(scale[0] - scale[1]) <= tolerance && std::abs(scale[1] - scale[2]) <= tolerance;
}

SceneFieldState channel_state(const SceneTransformNode& node, Channel channel) noexcept {
    switch (channel) {
    case Channel::translation:
        return node.location_state;
    case Channel::rotation:
        return node.rotation_state;
    case Channel::scale:
        return node.scale_state;
    }
    return SceneFieldState::absent;
}

SceneFieldState absolute_state(const SceneTransformNode& node, Channel channel) noexcept {
    switch (channel) {
    case Channel::translation:
        return node.absolute_location_state;
    case Channel::rotation:
        return node.absolute_rotation_state;
    case Channel::scale:
        return node.absolute_scale_state;
    }
    return SceneFieldState::absent;
}

bool absolute_value(const SceneTransformNode& node, Channel channel) noexcept {
    switch (channel) {
    case Channel::translation:
        return node.absolute_location;
    case Channel::rotation:
        return node.absolute_rotation;
    case Channel::scale:
        return node.absolute_scale;
    }
    return false;
}

SceneTransformField absolute_field(Channel channel) noexcept {
    switch (channel) {
    case Channel::translation:
        return SceneTransformField::absolute_location;
    case Channel::rotation:
        return SceneTransformField::absolute_rotation;
    case Channel::scale:
        return SceneTransformField::absolute_scale;
    }
    return SceneTransformField::none;
}

SceneTransformField local_field(Channel channel) noexcept {
    switch (channel) {
    case Channel::translation:
        return SceneTransformField::relative_location;
    case Channel::rotation:
        return SceneTransformField::relative_rotation;
    case Channel::scale:
        return SceneTransformField::relative_scale;
    }
    return SceneTransformField::none;
}

Status block(SceneTransformOutcome& result, SceneTransformOutcome& out,
             SceneTransformBlocker blocker, std::uint32_t export_index, SceneTransformField field) {
    result.state = SceneTransformState::blocked;
    result.blocker = blocker;
    result.blocker_export_index = export_index;
    result.blocker_field = field;
    result.world_rotation = {0.0, 0.0, 0.0, 0.0};
    result.world_translation = {0.0, 0.0, 0.0};
    result.world_scale = {0.0, 0.0, 0.0};
    out = result;
    return {};
}

/** Classifies the stored AttachParent without blindly subtracting from the raw ref. */
ParentEdge classify_parent_edge(const Package& package, const SceneTransformNode& fields) noexcept {
    if (fields.parent_state != SceneFieldState::present) {
        return {fields.parent_state == SceneFieldState::skipped ? ParentEdgeKind::skipped
                                                                : ParentEdgeKind::absent,
                0U};
    }
    const PackageIndexClassification classified = classify_reference(package, fields.parent_ref);
    switch (classified.kind) {
    case PackageIndexKind::null_reference:
        return {ParentEdgeKind::null_root, 0U};
    case PackageIndexKind::imported_reference:
        return {ParentEdgeKind::imported, 0U};
    case PackageIndexKind::local_export:
        return {ParentEdgeKind::local, static_cast<std::uint32_t>(classified.resolved_index)};
    case PackageIndexKind::invalid:
        break;
    }
    return {ParentEdgeKind::invalid, 0U};
}

/** True when all three absolute flags are present and explicitly true. */
bool all_channels_absolute(const SceneTransformNode& node) noexcept {
    for (Channel channel : {Channel::translation, Channel::rotation, Channel::scale}) {
        if (absolute_state(node, channel) != SceneFieldState::present ||
            !absolute_value(node, channel)) {
            return false;
        }
    }
    return true;
}

/** Only a non-null local parent edge needs chain traversal. */
bool needs_parent_edge(const SceneTransformNode& node) noexcept {
    return node.parent_state == SceneFieldState::present && node.parent_ref > 0 &&
           !all_channels_absolute(node);
}

Status collect_chain(const Package& package, std::uint32_t start_export,
                     const SceneTransformNodeReader& reader, std::vector<ChainNode>& chain) {
    std::vector<std::uint32_t> visited;
    std::uint32_t current = start_export;
    while (true) {
        ChainNode node;
        node.export_index = current;
        const Status status = reader(package, current, node.fields);
        if (!status) {
            return status;
        }
        chain.push_back(std::move(node));
        visited.push_back(current);
        if (!needs_parent_edge(chain.back().fields)) {
            break;
        }
        const ParentEdge edge = classify_parent_edge(package, chain.back().fields);
        if (edge.kind == ParentEdgeKind::invalid) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "AttachParent references outside the package tables",
                                              GSection));
        }
        if (edge.kind != ParentEdgeKind::local) {
            break;
        }
        if (std::find(visited.begin(), visited.end(), edge.export_index) != visited.end()) {
            chain.back().cycle_detected = true;
            break;
        }
        if (visited.size() >= GMaxTransformDepth) {
            chain.back().limit_detected = true;
            break;
        }
        current = edge.export_index;
    }
    return {};
}

Status read_scene_node(const Package& package, std::uint32_t export_index,
                       SceneTransformNode& out) {
    ValueResult<SceneComponentFieldsDecode> decoded =
        decode_scene_component_fields(package, export_index);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    SceneTransformNode node;
    node.parent_state = decoded->attach_parent_state;
    node.socket_state = decoded->attach_socket_name_state;
    node.location_state = decoded->relative_location_state;
    node.rotation_state = decoded->relative_rotation_state;
    node.scale_state = decoded->relative_scale3d_state;
    node.absolute_location_state = decoded->absolute_location_state;
    node.absolute_rotation_state = decoded->absolute_rotation_state;
    node.absolute_scale_state = decoded->absolute_scale_state;
    node.parent_ref = decoded->attach_parent_ref;
    node.socket_is_none = decoded->is_socket_name_none;
    node.absolute_location = decoded->absolute_location_decoded && decoded->absolute_location_value;
    node.absolute_rotation = decoded->absolute_rotation_decoded && decoded->absolute_rotation_value;
    node.absolute_scale = decoded->absolute_scale_decoded && decoded->absolute_scale_value;
    if (decoded->absolute_location_state == SceneFieldState::present &&
        !decoded->absolute_location_decoded) {
        node.absolute_location_state = SceneFieldState::skipped;
    }
    if (decoded->absolute_rotation_state == SceneFieldState::present &&
        !decoded->absolute_rotation_decoded) {
        node.absolute_rotation_state = SceneFieldState::skipped;
    }
    if (decoded->absolute_scale_state == SceneFieldState::present &&
        !decoded->absolute_scale_decoded) {
        node.absolute_scale_state = SceneFieldState::skipped;
    }
    for (std::size_t index = 0U; index < 3U; ++index) {
        node.local_location[index] = decoded->relative_location[index];
        node.local_scale[index] = decoded->relative_scale3d[index];
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        node.local_rotation[index] = decoded->relative_rotation[index];
    }
    node.rotation_kind = decoded->rotation_representation == SceneRotationRepresentation::quaternion
                             ? SceneTransformRotationKind::quaternion
                             : SceneTransformRotationKind::rotator;
    node.has_local_rotation = decoded->relative_rotation_decoded;
    node.has_local_location = decoded->relative_location_decoded;
    node.has_local_scale = decoded->relative_scale3d_decoded;
    out = node;
    return {};
}

bool prove_scene_component(const Package& package, std::int32_t class_ref) {
    return class_ref_proof(package, class_ref, GSceneComponentClassPath) == ClassProof::proved;
}

} // namespace

Status resolve_scene_component_world_transform(const Package& package, std::uint32_t start_export,
                                               const SceneTransformNodeReader& reader,
                                               const SceneTransformClassProver& prover,
                                               SceneTransformOutcome& out) {
    if (start_export >= package.exports.entries().size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    if (!reader || !prover) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Field reader and class prover are required", GSection));
    }
    if (!prover(package, package.exports.entries()[start_export].class_index)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Start export is not a proved local SceneComponent",
                                          GSection));
    }

    SceneTransformOutcome result;
    std::vector<ChainNode> chain;
    const Status collected = collect_chain(package, start_export, reader, chain);
    if (!collected) {
        return collected;
    }

    const ChainNode& requested = chain.front();
    result.local_rotation = requested.fields.local_rotation;
    result.local_translation = requested.fields.local_location;
    result.local_scale = requested.fields.local_scale;
    result.rotation_kind = requested.fields.rotation_kind;
    result.has_local_rotation = requested.fields.has_local_rotation;
    result.has_local_location = requested.fields.has_local_location;
    result.has_local_scale = requested.fields.has_local_scale;

    Frame parent_frame{};
    for (std::size_t reverse = chain.size(); reverse > 0U; --reverse) {
        const ChainNode& node = chain[reverse - 1U];
        const SceneTransformNode& fields = node.fields;

        // 1. Required local channels in Translation, Rotation, Scale order.
        for (Channel channel : {Channel::translation, Channel::rotation, Channel::scale}) {
            if (channel_state(fields, channel) != SceneFieldState::present) {
                return block(result, out, SceneTransformBlocker::field_missing, node.export_index,
                             local_field(channel));
            }
        }

        // 2. Parent edge existence / import classification (before absolute flags).
        const ParentEdge edge = classify_parent_edge(package, fields);
        if (edge.kind == ParentEdgeKind::invalid) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "AttachParent references outside the package tables",
                                              GSection));
        }
        if (edge.kind == ParentEdgeKind::absent || edge.kind == ParentEdgeKind::skipped) {
            if (!all_channels_absolute(fields)) {
                const SceneTransformBlocker blocker = edge.kind == ParentEdgeKind::absent
                                                          ? SceneTransformBlocker::parent_absent
                                                          : SceneTransformBlocker::parent_skipped;
                return block(result, out, blocker, node.export_index,
                             SceneTransformField::attach_parent);
            }
        } else if (edge.kind == ParentEdgeKind::imported) {
            if (!all_channels_absolute(fields)) {
                return block(result, out, SceneTransformBlocker::parent_imported, node.export_index,
                             SceneTransformField::attach_parent);
            }
        }

        bool inherited[3] = {false, false, false};
        if (edge.kind != ParentEdgeKind::null_root && !all_channels_absolute(fields)) {
            // 3. Absolute flag presence on a non-null parent edge.
            for (Channel channel : {Channel::translation, Channel::rotation, Channel::scale}) {
                if (absolute_state(fields, channel) != SceneFieldState::present) {
                    return block(result, out, SceneTransformBlocker::absolute_flag_absent,
                                 node.export_index, absolute_field(channel));
                }
                inherited[static_cast<std::size_t>(channel)] = !absolute_value(fields, channel);
            }
        }
        const bool any_inherited = inherited[0] || inherited[1] || inherited[2];

        if (any_inherited) {
            // 4. Local parent class proof.
            if (edge.kind == ParentEdgeKind::local &&
                !prover(package, package.exports.entries()[edge.export_index].class_index)) {
                return block(result, out, SceneTransformBlocker::parent_unproved, edge.export_index,
                             SceneTransformField::attach_parent);
            }
            // 5. Socket name.
            if (fields.socket_state != SceneFieldState::present || !fields.socket_is_none) {
                return block(result, out, SceneTransformBlocker::socket_unknown, node.export_index,
                             SceneTransformField::attach_socket_name);
            }
        }

        // 6. Cycle / depth limit.
        if (node.cycle_detected) {
            return block(result, out, SceneTransformBlocker::cycle, node.export_index,
                         SceneTransformField::attach_parent);
        }
        if (node.limit_detected) {
            return block(result, out, SceneTransformBlocker::limit, node.export_index,
                         SceneTransformField::attach_parent);
        }

        // 7. Unsupported basis composition.
        if (any_inherited) {
            if (reverse == chain.size() || !parent_frame.complete) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Inherited channel has no complete parent frame",
                                                  GSection));
            }
            if (inherited[1] || inherited[2]) {
                if (!uniform_positive_scale(parent_frame.scale)) {
                    const SceneTransformField field = inherited[1]
                                                          ? SceneTransformField::relative_rotation
                                                          : SceneTransformField::relative_scale;
                    return block(result, out, SceneTransformBlocker::unsupported_composition,
                                 node.export_index, field);
                }
            }
        }

        // 8. Numeric validity of local channels.
        if (!is_finite(fields.local_location)) {
            return block(result, out, SceneTransformBlocker::invalid_numerics, node.export_index,
                         SceneTransformField::relative_location);
        }
        if (!is_finite(fields.local_scale)) {
            return block(result, out, SceneTransformBlocker::invalid_numerics, node.export_index,
                         SceneTransformField::relative_scale);
        }
        Quat local_quat{};
        if (!local_rotation_quat(fields, local_quat)) {
            return block(result, out, SceneTransformBlocker::invalid_numerics, node.export_index,
                         SceneTransformField::relative_rotation);
        }

        const Vec3 local_translation = fields.local_location;
        const Vec3 local_scale = fields.local_scale;
        Frame frame{};
        if (!any_inherited) {
            frame.translation = local_translation;
            frame.rotation = local_quat;
            frame.scale = local_scale;
        } else {
            const Vec3 scaled_local{parent_frame.scale[0] * local_translation[0],
                                    parent_frame.scale[1] * local_translation[1],
                                    parent_frame.scale[2] * local_translation[2]};
            const Vec3 rotated = rotate_vector(parent_frame.rotation, scaled_local);
            const Vec3 translation = inherited[0] ? Vec3{parent_frame.translation[0] + rotated[0],
                                                         parent_frame.translation[1] + rotated[1],
                                                         parent_frame.translation[2] + rotated[2]}
                                                  : local_translation;
            Quat rotation = local_quat;
            if (inherited[1] &&
                !normalize_quat(multiply_quat(parent_frame.rotation, local_quat), rotation)) {
                return block(result, out, SceneTransformBlocker::invalid_numerics,
                             node.export_index, SceneTransformField::relative_rotation);
            }
            const Vec3 scale = inherited[2] ? Vec3{parent_frame.scale[0] * local_scale[0],
                                                   parent_frame.scale[1] * local_scale[1],
                                                   parent_frame.scale[2] * local_scale[2]}
                                            : local_scale;
            // 9. Derived numeric validity.
            if (!is_finite(scaled_local) || !is_finite(rotated) || !is_finite(translation)) {
                return block(result, out, SceneTransformBlocker::invalid_numerics,
                             node.export_index, SceneTransformField::relative_location);
            }
            if (!is_finite(rotation)) {
                return block(result, out, SceneTransformBlocker::invalid_numerics,
                             node.export_index, SceneTransformField::relative_rotation);
            }
            if (!is_finite(scale)) {
                return block(result, out, SceneTransformBlocker::invalid_numerics,
                             node.export_index, SceneTransformField::relative_scale);
            }
            frame.translation = translation;
            frame.rotation = rotation;
            frame.scale = scale;
        }
        if (!is_finite(frame.translation)) {
            return block(result, out, SceneTransformBlocker::invalid_numerics, node.export_index,
                         SceneTransformField::relative_location);
        }
        if (!is_finite(frame.rotation)) {
            return block(result, out, SceneTransformBlocker::invalid_numerics, node.export_index,
                         SceneTransformField::relative_rotation);
        }
        if (!is_finite(frame.scale)) {
            return block(result, out, SceneTransformBlocker::invalid_numerics, node.export_index,
                         SceneTransformField::relative_scale);
        }
        frame.complete = true;
        parent_frame = frame;
    }

    result.state = SceneTransformState::complete;
    result.blocker = SceneTransformBlocker::none;
    result.blocker_export_index = UINT32_MAX;
    result.blocker_field = SceneTransformField::none;
    result.world_rotation = parent_frame.rotation;
    result.world_translation = parent_frame.translation;
    result.world_scale = parent_frame.scale;
    out = result;
    return {};
}

Status resolve_scene_component_world_transform(const Package& package, std::uint32_t start_export,
                                               SceneTransformOutcome& out) {
    return resolve_scene_component_world_transform(package, start_export, read_scene_node,
                                                   prove_scene_component, out);
}

} // namespace libuasset
