#include <libuasset/advanced/blueprint/animation_blueprint.h>

#include <cstdint>
#include <cstring>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "animation-blueprint";

/** Maps a Blueprint object kind to an animation variant. */
std::uint32_t animation_variant(std::uint32_t object_kind) noexcept {
    if (object_kind == LU_BLUEPRINT_OBJECT_ANIM_BLUEPRINT) {
        return LU_ANIMATION_BLUEPRINT_VARIANT_BLUEPRINT;
    }
    if (object_kind == LU_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS) {
        return LU_ANIMATION_BLUEPRINT_VARIANT_GENERATED_CLASS;
    }
    return LU_ANIMATION_BLUEPRINT_VARIANT_NONE;
}

/** Copies one named boolean field into the typed info when present. */
lu_status read_animation_bool(const lu_blueprint_object* object, std::uint32_t field_id,
                              std::uint8_t* out_has, std::uint8_t* out_value, lu_error* error) {
    std::uint8_t value = 0U;
    std::uint8_t present = 0U;
    const lu_status status =
        lu_blueprint_object_get_bool(object, field_id, &value, &present, error);
    if (status != LU_OK) {
        return status;
    }
    *out_has = present;
    *out_value = present != 0U ? value : 0U;
    return LU_OK;
}

} // namespace

lu_status lu_animation_blueprint_get_info(const lu_blueprint_object* object,
                                          lu_animation_blueprint_info* out_info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (object == nullptr || out_info == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Object and output are required", GSection);
            }
            lu_blueprint_object_info base{};
            lu_status status = lu_blueprint_object_get_info(object, &base, error);
            if (status != LU_OK) {
                return status;
            }
            lu_animation_blueprint_info result{};
            result.struct_size = sizeof(result);
            result.variant = animation_variant(base.kind);
            result.object_kind = base.kind;
            result.export_index = base.export_index;
            result.tag_count = base.tag_count;
            result.unknown_field_count = base.unknown_field_count;
            result.opaque_value_count = base.opaque_value_count;
            if (result.variant != LU_ANIMATION_BLUEPRINT_VARIANT_NONE) {
                result.target_skeleton_ref = base.target_skeleton_ref;
                result.has_target_skeleton = base.has_target_skeleton;
                result.group_count = lu_blueprint_object_anim_group_count(object);
                status = read_animation_bool(object, LU_BLUEPRINT_FIELD_B_IS_TEMPLATE,
                                             &result.has_is_template, &result.is_template, error);
                if (status != LU_OK) {
                    return status;
                }
                status = read_animation_bool(
                    object, LU_BLUEPRINT_FIELD_B_USE_MULTITHREADED_ANIMATION_UPDATE,
                    &result.has_multithreaded_update, &result.multithreaded_update, error);
                if (status != LU_OK) {
                    return status;
                }
                status = read_animation_bool(
                    object, LU_BLUEPRINT_FIELD_B_WARN_ABOUT_BLUEPRINT_USAGE,
                    &result.has_warn_about_usage, &result.warn_about_usage, error);
                if (status != LU_OK) {
                    return status;
                }
                status = read_animation_bool(
                    object, LU_BLUEPRINT_FIELD_B_ENABLE_LINKED_ANIM_LAYER_INSTANCE_SHARING,
                    &result.has_linked_anim_layer_instance_sharing,
                    &result.linked_anim_layer_instance_sharing, error);
                if (status != LU_OK) {
                    return status;
                }
            }
            *out_info = result;
            return LU_OK;
        },
        GSection, "Unexpected animation Blueprint info failure");
}

lu_status lu_animation_blueprint_read(lu_package* package, uint32_t export_index,
                                      const lu_blueprint_format* format,
                                      const lu_blueprint_object_context* context,
                                      lu_animation_blueprint_info* out_info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            lu_blueprint_object* object = nullptr;
            const lu_status decode_status =
                lu_blueprint_decode_object(package, export_index, format, context, &object, error);
            if (decode_status != LU_OK) {
                return decode_status;
            }
            const lu_status info_status = lu_animation_blueprint_get_info(object, out_info, error);
            lu_blueprint_object_release(object);
            return info_status;
        },
        GSection, "Unexpected animation Blueprint read failure");
}

lu_status lu_animation_blueprint_get_target_skeleton(const lu_package* package,
                                                     const lu_blueprint_object* object,
                                                     uint8_t* out_present, int32_t* out_ref,
                                                     lu_string* out_path, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || object == nullptr || out_present == nullptr ||
                out_ref == nullptr || out_path == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, object and outputs are required", GSection);
            }
            lu_animation_blueprint_info info{};
            const lu_status info_status = lu_animation_blueprint_get_info(object, &info, error);
            if (info_status != LU_OK) {
                return info_status;
            }
            std::uint8_t present = 0U;
            std::int32_t reference = 0;
            lu_status status = lu_blueprint_object_get_ref(
                object, LU_BLUEPRINT_FIELD_TARGET_SKELETON, &reference, &present, error);
            if (status != LU_OK) {
                return status;
            }
            if (info.variant == LU_ANIMATION_BLUEPRINT_VARIANT_NONE) {
                present = 0U;
                reference = 0;
            }
            lu_string path{};
            if (present != 0U && reference != 0) {
                lu_string resolved{};
                status = lu_package_resolve_reference(const_cast<lu_package*>(package), reference,
                                                      &resolved, error);
                if (status != LU_OK) {
                    return status;
                }
                path = resolved;
            }
            *out_present = present;
            *out_ref = present != 0U ? reference : 0;
            *out_path = path;
            return LU_OK;
        },
        GSection, "Unexpected animation Blueprint target skeleton failure");
}
