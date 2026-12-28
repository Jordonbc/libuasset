// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_scene_components.h>
#include <libuasset/advanced/world/world_scene_transform.h>

#include <cstdint>
#include <cstring>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/world_scene_transform.h"

namespace {

using libuasset::SceneTransformBlocker;
using libuasset::SceneTransformField;
using libuasset::SceneTransformOutcome;
using libuasset::SceneTransformRotationKind;
using libuasset::SceneTransformState;
using libuasset::c_api_detail::guard_tagged_operation;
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
