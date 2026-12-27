// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/animation_blueprint.h>

#include <cstdint>
#include <cstring>

#include "api/advanced/blueprint/c_api_blueprint_format_resolve.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "animation-blueprint";

/** Maps a Blueprint object kind to an animation variant. */
std::uint32_t animation_variant(std::uint32_t object_kind) noexcept {
    if (object_kind == UASSET_BLUEPRINT_OBJECT_ANIM_BLUEPRINT) {
        return UASSET_ANIMATION_BLUEPRINT_VARIANT_BLUEPRINT;
    }
    if (object_kind == UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS) {
        return UASSET_ANIMATION_BLUEPRINT_VARIANT_GENERATED_CLASS;
    }
    return UASSET_ANIMATION_BLUEPRINT_VARIANT_NONE;
}

/** Copies one named boolean field into the typed info when present. */
uasset_status read_animation_bool(const uasset_blueprint_object* object, std::uint32_t field_id,
                                  std::uint8_t* out_has, std::uint8_t* out_value,
                                  uasset_error* error) {
    std::uint8_t value = 0U;
    std::uint8_t present = 0U;
    const uasset_status status =
        uasset_blueprint_object_get_bool(object, field_id, &value, &present, error);
    if (status != UASSET_OK) {
        return status;
    }
    *out_has = present;
    *out_value = present != 0U ? value : 0U;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_animation_blueprint_get_info(const uasset_blueprint_object* object,
                                                  uasset_animation_blueprint_info* out_info,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Object and output are required", GSection);
            }
            uasset_blueprint_object_info base{};
            uasset_status status = uasset_blueprint_object_get_info(object, &base, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_animation_blueprint_info result{};
            result.struct_size = sizeof(result);
            result.variant = animation_variant(base.kind);
            result.object_kind = base.kind;
            result.export_index = base.export_index;
            result.tag_count = base.tag_count;
            result.unknown_field_count = base.unknown_field_count;
            result.opaque_value_count = base.opaque_value_count;
            if (result.variant != UASSET_ANIMATION_BLUEPRINT_VARIANT_NONE) {
                result.target_skeleton_ref = base.target_skeleton_ref;
                result.has_target_skeleton = base.has_target_skeleton;
                result.group_count = uasset_blueprint_object_anim_group_count(object);
                status = read_animation_bool(object, UASSET_BLUEPRINT_FIELD_B_IS_TEMPLATE,
                                             &result.has_is_template, &result.is_template, error);
                if (status != UASSET_OK) {
                    return status;
                }
                status = read_animation_bool(
                    object, UASSET_BLUEPRINT_FIELD_B_USE_MULTITHREADED_ANIMATION_UPDATE,
                    &result.has_multithreaded_update, &result.multithreaded_update, error);
                if (status != UASSET_OK) {
                    return status;
                }
                status = read_animation_bool(
                    object, UASSET_BLUEPRINT_FIELD_B_WARN_ABOUT_BLUEPRINT_USAGE,
                    &result.has_warn_about_usage, &result.warn_about_usage, error);
                if (status != UASSET_OK) {
                    return status;
                }
                status = read_animation_bool(
                    object, UASSET_BLUEPRINT_FIELD_B_ENABLE_LINKED_ANIM_LAYER_INSTANCE_SHARING,
                    &result.has_linked_anim_layer_instance_sharing,
                    &result.linked_anim_layer_instance_sharing, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            *out_info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected animation Blueprint info failure");
}

uasset_status uasset_animation_blueprint_read(uasset_package* package, uint32_t export_index,
                                              const uasset_blueprint_format* format,
                                              const uasset_blueprint_object_context* context,
                                              uasset_animation_blueprint_info* out_info,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            uasset_blueprint_object* object = nullptr;
            const uasset_status decode_status = uasset_blueprint_decode_object(
                package, export_index, format, context, &object, error);
            if (decode_status != UASSET_OK) {
                return decode_status;
            }
            const uasset_status info_status =
                uasset_animation_blueprint_get_info(object, out_info, error);
            uasset_blueprint_object_release(object);
            return info_status;
        },
        GSection, "Unexpected animation Blueprint read failure");
}

uasset_status uasset_animation_blueprint_read_auto(uasset_package* package, uint32_t export_index,
                                                   const uasset_blueprint_format* format_or_null,
                                                   const uasset_blueprint_object_context* context,
                                                   uasset_animation_blueprint_info* out_info,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            uasset_blueprint_format resolved{};
            const uasset_status format_status =
                libuasset::c_api_blueprint_detail::resolve_public_blueprint_format(
                    *package, format_or_null, resolved, error);
            if (format_status != UASSET_OK) {
                return format_status;
            }
            return uasset_animation_blueprint_read(package, export_index, &resolved, context,
                                                   out_info, error);
        },
        GSection, "Unexpected animation Blueprint auto read failure");
}

uasset_status uasset_animation_blueprint_get_target_skeleton(const uasset_package* package,
                                                             const uasset_blueprint_object* object,
                                                             uint8_t* out_present, int32_t* out_ref,
                                                             uasset_string* out_path,
                                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || object == nullptr || out_present == nullptr ||
                out_ref == nullptr || out_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, object and outputs are required", GSection);
            }
            uasset_animation_blueprint_info info{};
            const uasset_status info_status =
                uasset_animation_blueprint_get_info(object, &info, error);
            if (info_status != UASSET_OK) {
                return info_status;
            }
            std::uint8_t present = 0U;
            std::int32_t reference = 0;
            uasset_status status = uasset_blueprint_object_get_ref(
                object, UASSET_BLUEPRINT_FIELD_TARGET_SKELETON, &reference, &present, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (info.variant == UASSET_ANIMATION_BLUEPRINT_VARIANT_NONE) {
                present = 0U;
                reference = 0;
            }
            uasset_string path{};
            if (present != 0U && reference != 0) {
                uasset_string resolved{};
                status = uasset_package_resolve_reference(const_cast<uasset_package*>(package),
                                                          reference, &resolved, error);
                if (status != UASSET_OK) {
                    return status;
                }
                path = resolved;
            }
            *out_present = present;
            *out_ref = present != 0U ? reference : 0;
            *out_path = path;
            return UASSET_OK;
        },
        GSection, "Unexpected animation Blueprint target skeleton failure");
}
