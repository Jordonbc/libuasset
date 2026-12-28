// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_scene_components.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/world_scene_semantics.h"

/** Opaque decoded ULevel reflected Actors package-index array. */
struct uasset_level_actor_list {
    /** Fixed presence state and count. */
    uasset_level_actor_list_info info{};
    /** Stored actor package indices in array order. */
    std::vector<std::int32_t> actor_refs;
};

/** Opaque decoded reflected scene component field profile. */
struct uasset_scene_component_fields {
    /** Fixed decoded summary. */
    uasset_scene_component_fields_info info{};
    /** Stored AttachChildren package indices in array order. */
    std::vector<std::int32_t> attach_children;
};

namespace {

using libuasset::ActorContainmentDecode;
using libuasset::ActorRootDecode;
using libuasset::ComponentOwnerDecode;
using libuasset::LevelActorListDecode;
using libuasset::LevelActorMembershipDecode;
using libuasset::Package;
using libuasset::PackageIndexClassification;
using libuasset::PackageIndexKind;
using libuasset::SceneComponentFieldsDecode;
using libuasset::SceneFieldState;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = libuasset::GWorldSceneSemanticsSection;

/** Classifies one raw package index into the public reference kind. */
std::uint32_t public_reference_kind(const Package& package, std::int32_t raw) {
    const PackageIndexClassification classified = libuasset::classify_reference(package, raw);
    switch (classified.kind) {
    case PackageIndexKind::null_reference:
        return UASSET_REFERENCE_NULL;
    case PackageIndexKind::local_export:
        return UASSET_REFERENCE_EXPORT;
    case PackageIndexKind::imported_reference:
        return UASSET_REFERENCE_IMPORT;
    case PackageIndexKind::invalid:
        return UASSET_REFERENCE_INVALID;
    }
    return UASSET_REFERENCE_INVALID;
}

/** Adjusts a checked public structure size: zero is accepted as current size. */
bool accept_input_size(std::uint32_t size, std::size_t expected) noexcept {
    return size == 0U || size >= expected;
}

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Validates a handle plus output pointer pair before reading fixed info. */
uasset_status require_handle_and_output(const void* handle, const void* out, uasset_error* error) {
    if (handle == nullptr || out == nullptr) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Handle and output are required");
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_level_reflected_actors(const uasset_package* package,
                                                           uint32_t level_export_index,
                                                           uasset_level_actor_list** out,
                                                           uasset_error* error) {
    return uasset_package_decode_level_reflected_actors_with_context(package, level_export_index,
                                                                     nullptr, out, error);
}

uasset_status uasset_package_decode_level_reflected_actors_with_context(
    const uasset_package* package, uint32_t level_export_index,
    uasset_external_schema_context* context, uasset_level_actor_list** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            if (level_export_index >= package->package.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            const ValueResult<LevelActorListDecode> decoded =
                libuasset::decode_level_reflected_actors_with_context(package->package,
                                                                      level_export_index, context);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_level_actor_list> handle(new uasset_level_actor_list());
            handle->info.struct_size = sizeof(handle->info);
            handle->info.state = static_cast<std::uint32_t>(decoded->state);
            handle->info.actor_count = static_cast<std::uint32_t>(decoded->actor_refs.size());
            handle->actor_refs = decoded->actor_refs;
            *out = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected reflected level actors decode failure");
}

uasset_status uasset_package_query_level_actor_membership(const uasset_package* package,
                                                          uint32_t level_export_index,
                                                          uasset_external_schema_context* context,
                                                          uasset_level_actor_membership_info* out,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            if (level_export_index >= package->package.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Level actor membership struct_size is too small");
            }
            const ValueResult<LevelActorMembershipDecode> decoded =
                libuasset::query_level_actor_membership(package->package, level_export_index,
                                                        context);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_level_actor_membership_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.reflected_state = static_cast<std::uint32_t>(decoded->reflected.state);
            result.reflected_count =
                static_cast<std::uint32_t>(decoded->reflected.actor_refs.size());
            result.reflected_provenance = static_cast<std::uint32_t>(decoded->reflected_provenance);
            result.native_state = static_cast<std::uint32_t>(decoded->native_state);
            result.native_blocker = static_cast<std::uint32_t>(decoded->native_blocker);
            result.native_count = 0U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected level actor membership query failure");
}

uasset_status uasset_level_actor_list_get_info(const uasset_level_actor_list* list,
                                               uasset_level_actor_list_info* out,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_handle_and_output(list, out, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Level actor info struct_size is too small");
            }
            *out = list->info;
            return UASSET_OK;
        },
        GSection, "Unexpected level actor list info read failure");
}

uasset_status uasset_level_actor_list_get_actor_ref(const uasset_level_actor_list* list,
                                                    uint32_t index, int32_t* out_ref,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (list == nullptr || out_ref == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Handle and output are required");
            }
            if (index >= list->actor_refs.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Actor index is out of range");
            }
            *out_ref = list->actor_refs[index];
            return UASSET_OK;
        },
        GSection, "Unexpected level actor reference read failure");
}

void uasset_level_actor_list_release(uasset_level_actor_list* list) {
    delete list;
}

uasset_status uasset_package_query_actor_containment(const uasset_package* package,
                                                     uint32_t actor_export_index,
                                                     uasset_actor_containment_info* out,
                                                     uasset_error* error) {
    return uasset_package_query_actor_containment_with_context(package, actor_export_index, nullptr,
                                                               out, error);
}

uasset_status uasset_package_query_actor_containment_with_context(
    const uasset_package* package, uint32_t actor_export_index,
    uasset_external_schema_context* context, uasset_actor_containment_info* out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            if (actor_export_index >= package->package.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Actor containment struct_size is too small");
            }
            const ValueResult<ActorContainmentDecode> decoded =
                libuasset::query_actor_containment_with_context(package->package,
                                                                actor_export_index, context);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_actor_containment_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.state = static_cast<std::uint32_t>(decoded->state);
            result.outer_export_index = decoded->outer_export_index;
            result.has_local_level_outer = decoded->has_local_level_outer ? 1U : 0U;
            result.outer_ref = decoded->outer_ref;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected actor containment query failure");
}

uasset_status uasset_package_query_component_owner(const uasset_package* package,
                                                   uint32_t component_export_index,
                                                   uasset_component_owner_info* out,
                                                   uasset_error* error) {
    return uasset_package_query_component_owner_with_context(package, component_export_index,
                                                             nullptr, out, error);
}

uasset_status uasset_package_query_component_owner_with_context(
    const uasset_package* package, uint32_t component_export_index,
    uasset_external_schema_context* context, uasset_component_owner_info* out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            if (component_export_index >= package->package.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Component owner struct_size is too small");
            }
            const ValueResult<ComponentOwnerDecode> decoded =
                libuasset::query_component_owner_with_context(package->package,
                                                              component_export_index, context);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_component_owner_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.state = static_cast<std::uint32_t>(decoded->state);
            result.actor_export_index = decoded->actor_export_index;
            result.has_actor_export = decoded->has_actor_export ? 1U : 0U;
            result.actor_ref = decoded->actor_ref;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected component owner query failure");
}

uasset_status uasset_package_resolve_actor_root_component(const uasset_package* package,
                                                          uint32_t actor_export_index,
                                                          uasset_actor_root_info* out,
                                                          uasset_error* error) {
    return uasset_package_resolve_actor_root_component_with_context(package, actor_export_index,
                                                                    nullptr, out, error);
}

uasset_status uasset_package_resolve_actor_root_component_with_context(
    const uasset_package* package, uint32_t actor_export_index,
    uasset_external_schema_context* context, uasset_actor_root_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            if (actor_export_index >= package->package.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Actor root struct_size is too small");
            }
            const ValueResult<ActorRootDecode> decoded =
                libuasset::resolve_actor_root_component_with_context(package->package,
                                                                     actor_export_index, context);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_actor_root_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.state = static_cast<std::uint32_t>(decoded->state);
            result.root_export_index = decoded->root_export_index;
            result.has_root_export = decoded->has_root_export ? 1U : 0U;
            result.root_ref = decoded->root_ref;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected actor root resolution failure");
}

uasset_status uasset_package_decode_scene_component_fields(const uasset_package* package,
                                                           uint32_t export_index,
                                                           uasset_scene_component_fields** out,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            if (export_index >= package->package.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            const ValueResult<SceneComponentFieldsDecode> decoded =
                libuasset::decode_scene_component_fields(package->package, export_index);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_scene_component_fields> handle(
                new uasset_scene_component_fields());
            uasset_scene_component_fields_info& info = handle->info;
            info.struct_size = sizeof(info);
            info.attach_parent_state = static_cast<std::uint32_t>(decoded->attach_parent_state);
            info.attach_socket_name_state =
                static_cast<std::uint32_t>(decoded->attach_socket_name_state);
            info.relative_location_state =
                static_cast<std::uint32_t>(decoded->relative_location_state);
            info.relative_rotation_state =
                static_cast<std::uint32_t>(decoded->relative_rotation_state);
            info.relative_scale3d_state =
                static_cast<std::uint32_t>(decoded->relative_scale3d_state);
            info.absolute_location_state =
                static_cast<std::uint32_t>(decoded->absolute_location_state);
            info.absolute_rotation_state =
                static_cast<std::uint32_t>(decoded->absolute_rotation_state);
            info.absolute_scale_state = static_cast<std::uint32_t>(decoded->absolute_scale_state);
            info.attach_children_state = static_cast<std::uint32_t>(decoded->attach_children_state);
            info.rotation_representation =
                decoded->rotation_representation == libuasset::SceneRotationRepresentation::rotator
                    ? static_cast<std::uint32_t>(UASSET_SCENE_ROTATION_ROTATOR)
                : decoded->rotation_representation ==
                        libuasset::SceneRotationRepresentation::quaternion
                    ? static_cast<std::uint32_t>(UASSET_SCENE_ROTATION_QUATERNION)
                    : static_cast<std::uint32_t>(UASSET_SCENE_ROTATION_NONE);
            info.attach_child_count = static_cast<std::uint32_t>(decoded->attach_children.size());
            info.attach_parent_ref = decoded->attach_parent_ref;
            info.attach_parent_ref_kind =
                decoded->has_attach_parent_ref
                    ? public_reference_kind(package->package, decoded->attach_parent_ref)
                    : static_cast<std::uint32_t>(UASSET_REFERENCE_INVALID);
            info.has_attach_parent_ref = decoded->has_attach_parent_ref ? 1U : 0U;
            info.relative_location_decoded = decoded->relative_location_decoded ? 1U : 0U;
            info.relative_rotation_decoded = decoded->relative_rotation_decoded ? 1U : 0U;
            info.relative_scale3d_decoded = decoded->relative_scale3d_decoded ? 1U : 0U;
            info.is_socket_name_none = decoded->is_socket_name_none ? 1U : 0U;
            info.absolute_location_value = decoded->absolute_location_value ? 1U : 0U;
            info.absolute_rotation_value = decoded->absolute_rotation_value ? 1U : 0U;
            info.absolute_scale_value = decoded->absolute_scale_value ? 1U : 0U;
            info.attach_children_decoded = decoded->attach_children_decoded ? 1U : 0U;
            info.attach_socket_name.index = decoded->attach_socket_name.index;
            info.attach_socket_name.number = decoded->attach_socket_name.number;
            if (decoded->relative_location_decoded) {
                std::memcpy(info.relative_location, decoded->relative_location,
                            sizeof(info.relative_location));
            }
            if (decoded->relative_scale3d_decoded) {
                std::memcpy(info.relative_scale3d, decoded->relative_scale3d,
                            sizeof(info.relative_scale3d));
            }
            if (decoded->relative_rotation_decoded) {
                std::memcpy(info.relative_rotation, decoded->relative_rotation,
                            sizeof(info.relative_rotation));
            }
            handle->attach_children = decoded->attach_children;
            *out = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected scene component fields decode failure");
}

uasset_status uasset_scene_component_fields_get_info(const uasset_scene_component_fields* fields,
                                                     uasset_scene_component_fields_info* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_handle_and_output(fields, out, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Scene component info struct_size is too small");
            }
            *out = fields->info;
            return UASSET_OK;
        },
        GSection, "Unexpected scene component info read failure");
}

uasset_status
uasset_scene_component_fields_get_attach_child(const uasset_scene_component_fields* fields,
                                               uint32_t index, int32_t* out_ref,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (fields == nullptr || out_ref == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Handle and output are required");
            }
            if (index >= fields->attach_children.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "AttachChildren index is out of range");
            }
            *out_ref = fields->attach_children[index];
            return UASSET_OK;
        },
        GSection, "Unexpected AttachChildren reference read failure");
}

void uasset_scene_component_fields_release(uasset_scene_component_fields* fields) {
    delete fields;
}
