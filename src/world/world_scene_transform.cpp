// SPDX-License-Identifier: MPL-2.0

#include "world/world_scene_transform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_util.h"
#include "world/world_scene_attachment.h"
#include "world/world_scene_semantics.h"
#include "world/world_semantic_constants.h"

namespace libuasset {
namespace {

using Quat = std::array<double, 4>;
using Vec3 = std::array<double, 3>;

constexpr const char* GSection = "world-scene-transform";
constexpr double GUniformScaleRelativeTolerance = 1e-9;
constexpr double GDegreesToRadians = 3.14159265358979323846 / 180.0;

enum class Channel : std::uint8_t { translation = 0, rotation = 1, scale = 2 };

struct Frame {
    Vec3 translation{};
    Quat rotation{0.0, 0.0, 0.0, 1.0};
    Vec3 scale{1.0, 1.0, 1.0};
    bool complete = false;
};

bool is_finite(const Vec3& value) noexcept {
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

bool is_finite(const Quat& value) noexcept {
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]) &&
           std::isfinite(value[3]);
}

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

bool valid_boundary_object_path(std::string_view path) noexcept {
    if (path.empty() || path.front() != '/' || path.back() == '/' || path.find("//") != path.npos ||
        path.find("::") != path.npos || path.back() == ':') {
        return false;
    }
    const std::size_t dot = path.find('.');
    if (dot == std::string_view::npos || dot <= 1U || dot + 1U >= path.size()) {
        return false;
    }
    const std::string_view package = path.substr(0U, dot);
    if (package.empty() || package.back() == '/' || package.find(':') != std::string_view::npos) {
        return false;
    }
    const std::string_view tail = path.substr(dot + 1U);
    const std::size_t colon = tail.find(':');
    const std::string_view object = colon == std::string_view::npos ? tail : tail.substr(0U, colon);
    if (object.empty() || object.find('.') != std::string_view::npos ||
        object.find(':') != std::string_view::npos) {
        return false;
    }
    if (colon != std::string_view::npos) {
        const std::string_view subobject = tail.substr(colon + 1U);
        if (subobject.empty() || subobject.find('.') != std::string_view::npos ||
            subobject.find(':') != std::string_view::npos ||
            tail.find(':', colon + 1U) != std::string_view::npos) {
            return false;
        }
    }
    return true;
}

Status normalize_boundary_frames(const std::vector<SceneTransformBoundaryFrame>& input,
                                 std::vector<SceneTransformBoundaryFrame>& output) {
    output = input;
    for (std::size_t index = 0U; index < output.size(); ++index) {
        SceneTransformBoundaryFrame& frame = output[index];
        if (!valid_boundary_object_path(frame.parent_object_path)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Boundary parent object path is not canonical",
                                              GSection));
        }
        for (std::size_t other = 0U; other < index; ++other) {
            if (object_paths_equal(frame.parent_object_path, output[other].parent_object_path)) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Duplicate boundary parent object path",
                                                  GSection));
            }
        }
        if (!is_finite(frame.translation) || !is_finite(frame.rotation) ||
            !is_finite(frame.scale)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Boundary frame numeric value is not finite",
                                              GSection));
        }
        Quat normalized{};
        if (!normalize_quat(frame.rotation, normalized)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Boundary rotation is not a valid quaternion",
                                              GSection));
        }
        frame.rotation = normalized;
    }
    return {};
}

SceneTransformProvenanceNode provenance_for(const SceneAttachmentNodeContext& node) {
    SceneTransformProvenanceNode provenance;
    provenance.kind =
        node.package_id == 0U ? SceneTransformNodeKind::local : SceneTransformNodeKind::external;
    provenance.package_id = node.package_id;
    provenance.package = node.package;
    provenance.handle = node.handle;
    provenance.export_index = node.export_index;
    provenance.path = node.package_path;
    return provenance;
}

} // namespace

Status read_scene_transform_node(const Package& package, std::uint32_t export_index,
                                 SceneTransformNode& out) {
    ValueResult<SceneComponentFieldsDecode> decoded =
        decode_scene_component_fields(package, export_index);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    SceneTransformNode node;
    node.parent_state = decoded->attach_parent_state;
    node.socket_state = decoded->attach_socket_name_state;
    if (node.socket_state == SceneFieldState::present) {
        node.socket_name = decoded->attach_socket_name;
        ValueResult<std::string> text = resolve_name_ref(package, node.socket_name);
        if (!text) {
            return std::unexpected(text.error());
        }
        node.socket_name_text = std::move(*text);
    }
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

Status resolve_scene_component_world_transform_with_context(
    const Package& package, const void* local_handle, std::uint32_t start_export,
    const uasset_external_schema_context* context,
    const std::vector<SceneTransformBoundaryFrame>& boundary_frames, SceneTransformExOutcome& out) {
    if (start_export >= package.exports.entries().size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    std::vector<SceneTransformBoundaryFrame> frames;
    const Status normalized = normalize_boundary_frames(boundary_frames, frames);
    if (!normalized) {
        return normalized;
    }

    SceneAttachmentNodeContext start;
    start.package = &package;
    start.handle = local_handle;
    start.package_id = 0U;
    start.export_index = start_export;
    start.package_path = local_package_path(package);
    const Status start_checked = prove_start_scene_component(start, context);
    if (!start_checked) {
        return start_checked;
    }

    SceneAttachmentTraversalOptions options;
    options.follow_all_parent_edges = false;
    options.prove_parents_immediately = true;
    options.boundary_frames = boundary_frames.empty() ? nullptr : &frames;
    std::vector<SceneAttachmentTraversalNode> chain;
    const Status traversed = traverse_scene_attachment_chain(start, context, options, chain);
    if (!traversed) {
        return traversed;
    }

    std::vector<SceneTransformProvenanceNode> nodes;
    for (const SceneAttachmentTraversalNode& item : chain) {
        nodes.push_back(provenance_for(item.identity));
        if (item.edge.boundary_applied) {
            SceneTransformProvenanceNode boundary_node;
            boundary_node.kind = SceneTransformNodeKind::caller_boundary;
            boundary_node.package_id = GWorldNoPackageId;
            boundary_node.package = nullptr;
            boundary_node.handle = nullptr;
            boundary_node.export_index = GWorldNoExport;
            boundary_node.path = item.edge.boundary.parent_object_path;
            nodes.push_back(std::move(boundary_node));
        }
    }

    SceneTransformOutcome result;
    const SceneTransformNode& requested = chain.front().fields;
    result.local_rotation = requested.local_rotation;
    result.local_translation = requested.local_location;
    result.local_scale = requested.local_scale;
    result.rotation_kind = requested.rotation_kind;
    result.has_local_rotation = requested.has_local_rotation;
    result.has_local_location = requested.has_local_location;
    result.has_local_scale = requested.has_local_scale;

    const auto commit = [&](SceneTransformBlocker blocker, std::uint32_t export_index,
                            SceneTransformField field, std::uint32_t node_index) -> Status {
        result.state = SceneTransformState::blocked;
        result.blocker = blocker;
        result.blocker_export_index = export_index;
        result.blocker_field = field;
        result.world_rotation = {0.0, 0.0, 0.0, 0.0};
        result.world_translation = {0.0, 0.0, 0.0};
        result.world_scale = {0.0, 0.0, 0.0};
        out.outcome = result;
        out.nodes = std::move(nodes);
        out.blocker_node_index = node_index;
        return {};
    };

    Frame parent_frame{};
    for (std::size_t reverse = chain.size(); reverse > 0U; --reverse) {
        const std::size_t node_index = reverse - 1U;
        const SceneAttachmentTraversalNode& node = chain[node_index];
        const SceneTransformNode& fields = node.fields;
        const SceneParentEdge& edge = node.edge;

        for (Channel channel : {Channel::translation, Channel::rotation, Channel::scale}) {
            if (channel_state(fields, channel) != SceneFieldState::present) {
                return commit(SceneTransformBlocker::field_missing, node.identity.export_index,
                              local_field(channel), static_cast<std::uint32_t>(node_index));
            }
        }

        const bool all_absolute = all_channels_absolute(fields);
        if (edge.state == SceneAttachmentState::absent) {
            if (!all_absolute) {
                return commit(SceneTransformBlocker::parent_absent, node.identity.export_index,
                              SceneTransformField::attach_parent,
                              static_cast<std::uint32_t>(node_index));
            }
        } else if (edge.reason == SceneAttachmentReason::parent_tag_skipped) {
            if (!all_absolute) {
                return commit(SceneTransformBlocker::parent_skipped, node.identity.export_index,
                              SceneTransformField::attach_parent,
                              static_cast<std::uint32_t>(node_index));
            }
        } else if (edge.reason == SceneAttachmentReason::import_package_unregistered &&
                   !edge.boundary_applied) {
            if (!all_absolute) {
                return commit(SceneTransformBlocker::parent_imported, node.identity.export_index,
                              SceneTransformField::attach_parent,
                              static_cast<std::uint32_t>(node_index));
            }
        } else if (edge.reason == SceneAttachmentReason::import_export_missing) {
            if (!all_absolute) {
                return commit(SceneTransformBlocker::parent_external_export_missing,
                              node.identity.export_index, SceneTransformField::attach_parent,
                              static_cast<std::uint32_t>(node_index));
            }
        } else if (edge.reason == SceneAttachmentReason::import_export_ambiguous) {
            if (!all_absolute) {
                return commit(SceneTransformBlocker::parent_external_export_ambiguous,
                              node.identity.export_index, SceneTransformField::attach_parent,
                              static_cast<std::uint32_t>(node_index));
            }
        }

        const bool root_edge = edge.state == SceneAttachmentState::explicit_null;
        bool inherited[3] = {false, false, false};
        if (!root_edge && !all_absolute) {
            for (Channel channel : {Channel::translation, Channel::rotation, Channel::scale}) {
                if (absolute_state(fields, channel) != SceneFieldState::present) {
                    return commit(SceneTransformBlocker::absolute_flag_absent,
                                  node.identity.export_index, absolute_field(channel),
                                  static_cast<std::uint32_t>(node_index));
                }
                inherited[static_cast<std::size_t>(channel)] = !absolute_value(fields, channel);
            }
        }
        const bool any_inherited = inherited[0] || inherited[1] || inherited[2];

        if (any_inherited) {
            const bool proof_failed_ancestry =
                edge.state == SceneAttachmentState::contradictory ||
                (edge.state == SceneAttachmentState::unresolved &&
                 (edge.reason == SceneAttachmentReason::ancestry_unresolved ||
                  edge.reason == SceneAttachmentReason::ancestry_unsupported ||
                  edge.reason == SceneAttachmentReason::ancestry_mismatch));
            if (proof_failed_ancestry) {
                return commit(SceneTransformBlocker::parent_unproved, edge.parent.export_index,
                              SceneTransformField::attach_parent,
                              static_cast<std::uint32_t>(node_index));
            }
            if (fields.socket_state != SceneFieldState::present || !fields.socket_is_none) {
                return commit(SceneTransformBlocker::socket_unknown, node.identity.export_index,
                              SceneTransformField::attach_socket_name,
                              static_cast<std::uint32_t>(node_index));
            }
        }

        if (edge.state == SceneAttachmentState::cycle) {
            return commit(SceneTransformBlocker::cycle, node.identity.export_index,
                          SceneTransformField::attach_parent,
                          static_cast<std::uint32_t>(node_index));
        }
        if (edge.state == SceneAttachmentState::limit) {
            return commit(SceneTransformBlocker::limit, node.identity.export_index,
                          SceneTransformField::attach_parent,
                          static_cast<std::uint32_t>(node_index));
        }

        Frame base{};
        if (any_inherited) {
            bool have_base = false;
            if (edge.boundary_applied) {
                base.translation = edge.boundary.translation;
                base.rotation = edge.boundary.rotation;
                base.scale = edge.boundary.scale;
                base.complete = true;
                have_base = true;
            } else if (reverse < chain.size() && parent_frame.complete) {
                base = parent_frame;
                have_base = true;
            }
            if (!have_base) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Inherited channel has no complete parent frame",
                                                  GSection));
            }
            if (inherited[1] || inherited[2]) {
                if (!uniform_positive_scale(base.scale)) {
                    const SceneTransformField field = inherited[1]
                                                          ? SceneTransformField::relative_rotation
                                                          : SceneTransformField::relative_scale;
                    return commit(SceneTransformBlocker::unsupported_composition,
                                  node.identity.export_index, field,
                                  static_cast<std::uint32_t>(node_index));
                }
            }
        }

        if (!is_finite(fields.local_location)) {
            return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                          SceneTransformField::relative_location,
                          static_cast<std::uint32_t>(node_index));
        }
        if (!is_finite(fields.local_scale)) {
            return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                          SceneTransformField::relative_scale,
                          static_cast<std::uint32_t>(node_index));
        }
        Quat local_quat{};
        if (!local_rotation_quat(fields, local_quat)) {
            return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                          SceneTransformField::relative_rotation,
                          static_cast<std::uint32_t>(node_index));
        }

        const Vec3 local_translation = fields.local_location;
        const Vec3 local_scale = fields.local_scale;
        Frame frame{};
        if (!any_inherited) {
            frame.translation = local_translation;
            frame.rotation = local_quat;
            frame.scale = local_scale;
        } else {
            const Vec3 scaled_local{base.scale[0] * local_translation[0],
                                    base.scale[1] * local_translation[1],
                                    base.scale[2] * local_translation[2]};
            const Vec3 rotated = rotate_vector(base.rotation, scaled_local);
            const Vec3 translation = inherited[0] ? Vec3{base.translation[0] + rotated[0],
                                                         base.translation[1] + rotated[1],
                                                         base.translation[2] + rotated[2]}
                                                  : local_translation;
            Quat rotation = local_quat;
            if (inherited[1] &&
                !normalize_quat(multiply_quat(base.rotation, local_quat), rotation)) {
                return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                              SceneTransformField::relative_rotation,
                              static_cast<std::uint32_t>(node_index));
            }
            const Vec3 scale =
                inherited[2] ? Vec3{base.scale[0] * local_scale[0], base.scale[1] * local_scale[1],
                                    base.scale[2] * local_scale[2]}
                             : local_scale;
            if (!is_finite(scaled_local) || !is_finite(rotated) || !is_finite(translation)) {
                return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                              SceneTransformField::relative_location,
                              static_cast<std::uint32_t>(node_index));
            }
            if (!is_finite(rotation)) {
                return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                              SceneTransformField::relative_rotation,
                              static_cast<std::uint32_t>(node_index));
            }
            if (!is_finite(scale)) {
                return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                              SceneTransformField::relative_scale,
                              static_cast<std::uint32_t>(node_index));
            }
            frame.translation = translation;
            frame.rotation = rotation;
            frame.scale = scale;
        }
        if (!is_finite(frame.translation)) {
            return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                          SceneTransformField::relative_location,
                          static_cast<std::uint32_t>(node_index));
        }
        if (!is_finite(frame.rotation)) {
            return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                          SceneTransformField::relative_rotation,
                          static_cast<std::uint32_t>(node_index));
        }
        if (!is_finite(frame.scale)) {
            return commit(SceneTransformBlocker::invalid_numerics, node.identity.export_index,
                          SceneTransformField::relative_scale,
                          static_cast<std::uint32_t>(node_index));
        }
        frame.complete = true;
        parent_frame = frame;
    }

    result.state = SceneTransformState::complete;
    result.blocker = SceneTransformBlocker::none;
    result.blocker_export_index = GWorldNoExport;
    result.blocker_field = SceneTransformField::none;
    result.world_rotation = parent_frame.rotation;
    result.world_translation = parent_frame.translation;
    result.world_scale = parent_frame.scale;
    out.outcome = result;
    out.nodes = std::move(nodes);
    out.blocker_node_index = GWorldNoExport;
    return {};
}

Status resolve_scene_component_world_transform(const Package& package, std::uint32_t start_export,
                                               SceneTransformOutcome& out) {
    static const std::vector<SceneTransformBoundaryFrame> GNoBoundaryFrames;
    SceneTransformExOutcome extended;
    const Status status = resolve_scene_component_world_transform_with_context(
        package, nullptr, start_export, nullptr, GNoBoundaryFrames, extended);
    if (!status) {
        return status;
    }
    out = extended.outcome;
    return {};
}

} // namespace libuasset
