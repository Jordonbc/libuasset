// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_scene_components.h>
#include <libuasset/advanced/world/world_scene_transform.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/world_scene_transform.h"

/** Opaque context-aware world-transform result with provenance. */
struct uasset_scene_component_world_transform_result {
    /** Fixed public transform info. */
    uasset_scene_component_world_transform_info info{};
    /** Recorded provenance nodes in start-to-root order. */
    std::vector<libuasset::SceneTransformProvenanceNode> nodes;
    /** Blocker provenance node index, or UINT32_MAX. */
    std::uint32_t blocker_node_index = UINT32_MAX;
};

namespace {

using libuasset::SceneTransformBlocker;
using libuasset::SceneTransformBoundaryFrame;
using libuasset::SceneTransformExOutcome;
using libuasset::SceneTransformField;
using libuasset::SceneTransformOutcome;
using libuasset::SceneTransformProvenanceNode;
using libuasset::SceneTransformRotationKind;
using libuasset::SceneTransformState;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-scene-transform";

std::uint32_t public_state(SceneTransformState state) noexcept {
    return static_cast<std::uint32_t>(state);
}

std::uint32_t public_blocker(SceneTransformBlocker blocker) noexcept {
    return static_cast<std::uint32_t>(blocker);
}

std::uint32_t public_field(SceneTransformField field) noexcept {
    return static_cast<std::uint32_t>(field);
}

std::uint8_t rotation_representation(SceneTransformRotationKind kind,
                                     bool has_local_rotation) noexcept {
    if (!has_local_rotation) {
        return static_cast<std::uint8_t>(UASSET_SCENE_ROTATION_NONE);
    }
    return kind == SceneTransformRotationKind::quaternion
               ? static_cast<std::uint8_t>(UASSET_SCENE_ROTATION_QUATERNION)
               : static_cast<std::uint8_t>(UASSET_SCENE_ROTATION_ROTATOR);
}

uasset_scene_component_world_transform_info
to_public(const SceneTransformOutcome& outcome) noexcept {
    uasset_scene_component_world_transform_info info;
    std::memset(&info, 0, sizeof(info));
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.state = public_state(outcome.state);
    info.blocker = public_blocker(outcome.blocker);
    info.blocker_export_index = outcome.blocker_export_index;
    info.blocker_field = public_field(outcome.blocker_field);
    const bool complete = outcome.state == SceneTransformState::complete;
    info.rotation_representation =
        rotation_representation(outcome.rotation_kind, outcome.has_local_rotation);
    info.has_world_transform = complete ? 1U : 0U;
    info.local_rotation_is_quaternion =
        info.rotation_representation == UASSET_SCENE_ROTATION_QUATERNION ? 1U : 0U;
    info.has_local_rotation = outcome.has_local_rotation ? 1U : 0U;
    info.has_local_translation = outcome.has_local_location ? 1U : 0U;
    info.has_local_scale = outcome.has_local_scale ? 1U : 0U;
    for (std::size_t index = 0U; index < 4U; ++index) {
        info.world_rotation[index] = complete ? outcome.world_rotation[index] : 0.0;
        info.local_rotation[index] = outcome.local_rotation[index];
    }
    for (std::size_t index = 0U; index < 3U; ++index) {
        info.world_translation[index] = complete ? outcome.world_translation[index] : 0.0;
        info.world_scale[index] = complete ? outcome.world_scale[index] : 0.0;
        info.local_translation[index] = outcome.local_translation[index];
        info.local_scale[index] = outcome.local_scale[index];
    }
    return info;
}

} // namespace

uasset_status uasset_package_resolve_scene_component_world_transform(
    const uasset_package* package, uint32_t export_index,
    uasset_scene_component_world_transform_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            if (out->struct_size != 0U && out->struct_size < sizeof(*out)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Scene component world transform struct_size is too small",
                                    GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            SceneTransformOutcome outcome;
            const libuasset::Status status =
                libuasset::resolve_scene_component_world_transform(source, export_index, outcome);
            if (!status) {
                return set_error(error, status.error());
            }
            *out = to_public(outcome);
            return UASSET_OK;
        },
        GSection, "Unexpected scene component transform resolution failure");
}

namespace {

bool accept_input_size(std::uint32_t size, std::size_t expected) noexcept {
    return size == 0U || size >= expected;
}

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

uasset_status copy_boundary_frames(const uasset_scene_component_boundary_frame* frames,
                                   uint32_t count, uasset_error* error,
                                   std::vector<SceneTransformBoundaryFrame>& out) {
    if (count != 0U && frames == nullptr) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Boundary frames pointer is NULL with nonzero count");
    }
    out.clear();
    if (count == 0U) {
        return UASSET_OK;
    }
    out.reserve(count);
    for (uint32_t index = 0U; index < count; ++index) {
        const uasset_scene_component_boundary_frame& source = frames[index];
        if (!accept_input_size(source.struct_size, sizeof(source)) || source.reserved != 0U) {
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                        "Boundary frame struct_size or reserved is invalid");
        }
        if (source.parent_object_path == nullptr) {
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                        "Boundary frame parent_object_path is NULL");
        }
        SceneTransformBoundaryFrame converted;
        converted.parent_object_path = source.parent_object_path;
        for (std::size_t axis = 0U; axis < 3U; ++axis) {
            converted.translation[axis] = source.translation[axis];
            converted.scale[axis] = source.scale[axis];
        }
        for (std::size_t component = 0U; component < 4U; ++component) {
            converted.rotation[component] = source.rotation[component];
        }
        out.push_back(std::move(converted));
    }
    return UASSET_OK;
}

uasset_scene_transform_node_info to_public_node(const SceneTransformProvenanceNode& node) noexcept {
    uasset_scene_transform_node_info info;
    std::memset(&info, 0, sizeof(info));
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.kind = static_cast<std::uint32_t>(node.kind);
    info.export_index = node.export_index;
    info.package_id = node.package_id;
    info.package = static_cast<const uasset_package*>(node.handle);
    return info;
}

} // namespace

uasset_status uasset_package_resolve_scene_component_world_transform_with_context(
    const uasset_package* package, uint32_t export_index, uasset_external_schema_context* context,
    const uasset_scene_component_boundary_frame* boundary_frames, uint32_t boundary_frame_count,
    uasset_scene_component_world_transform_result** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            std::vector<SceneTransformBoundaryFrame> frames;
            const uasset_status copied =
                copy_boundary_frames(boundary_frames, boundary_frame_count, error, frames);
            if (copied != UASSET_OK) {
                return copied;
            }
            SceneTransformExOutcome outcome;
            const libuasset::Status status =
                libuasset::resolve_scene_component_world_transform_with_context(
                    source, package, export_index, context, frames, outcome);
            if (!status) {
                return set_error(error, status.error());
            }
            std::unique_ptr<uasset_scene_component_world_transform_result> handle(
                new uasset_scene_component_world_transform_result());
            handle->info = to_public(outcome.outcome);
            handle->nodes = std::move(outcome.nodes);
            handle->blocker_node_index = outcome.blocker_node_index;
            *out = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected scene component transform resolution failure");
}

uasset_status uasset_scene_component_world_transform_result_get_info(
    const uasset_scene_component_world_transform_result* result,
    uasset_scene_component_world_transform_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Result and output are required");
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Scene component world transform struct_size is too small");
            }
            *out = result->info;
            return UASSET_OK;
        },
        GSection, "Unexpected scene component transform result info read failure");
}

uint32_t uasset_scene_component_world_transform_result_node_count(
    const uasset_scene_component_world_transform_result* result) {
    return result == nullptr ? 0U : static_cast<uint32_t>(result->nodes.size());
}

uasset_status uasset_scene_component_world_transform_result_get_node(
    const uasset_scene_component_world_transform_result* result, uint32_t node_index,
    uasset_scene_transform_node_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Result and output are required");
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Transform node info struct_size is too small");
            }
            if (node_index >= result->nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Node index is out of range");
            }
            *out = to_public_node(result->nodes[node_index]);
            return UASSET_OK;
        },
        GSection, "Unexpected scene component transform node read failure");
}

uasset_status uasset_scene_component_world_transform_result_get_node_path(
    const uasset_scene_component_world_transform_result* result, uint32_t node_index,
    uasset_string* out_path, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out_path == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Result and output are required");
            }
            if (node_index >= result->nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Node index is out of range");
            }
            return make_uasset_string(result->nodes[node_index].path, out_path, error);
        },
        GSection, "Unexpected scene component transform node path read failure");
}

uasset_status uasset_scene_component_world_transform_result_get_blocker_node(
    const uasset_scene_component_world_transform_result* result, uint32_t* out_node_index,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out_node_index == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Result and output are required");
            }
            *out_node_index = result->blocker_node_index;
            return UASSET_OK;
        },
        GSection, "Unexpected scene component transform blocker node read failure");
}

void uasset_scene_component_world_transform_result_release(
    uasset_scene_component_world_transform_result* result) {
    delete result;
}
