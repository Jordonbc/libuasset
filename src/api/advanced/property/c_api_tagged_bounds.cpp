// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/tagged_bounds.h>

#include <cstddef>
#include <cstdint>

#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_geometry_codec.h"

namespace {

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::property_detail;

constexpr const char* GSection = "tagged-bounds";
constexpr const char* GUnsupportedKind = "Unknown tagged bounds kind";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

uasset_float_struct_value to_c_value(const FloatStructWords& value) noexcept {
    uasset_float_struct_value out{};
    out.kind = value.kind;
    out.component_width = value.width;
    for (std::size_t index = 0U; index < value.bits.size(); ++index) {
        out.component_bits[index] = value.bits[index];
    }
    return out;
}

FloatStructWords to_decoded(const uasset_float_struct_value& value) noexcept {
    FloatStructWords out{};
    out.kind = value.kind;
    out.width = value.component_width;
    for (std::size_t index = 0U; index < out.bits.size(); ++index) {
        out.bits[index] = value.component_bits[index];
    }
    return out;
}

uasset_tagged_box2d_value to_c_value(const DecodedTaggedBox2D& value) noexcept {
    uasset_tagged_box2d_value out{};
    out.kind = value.high_precision != 0U ? UASSET_TAGGED_BOX2D : UASSET_TAGGED_BOX2F;
    out.present = value.present;
    out.min = to_c_value(value.min);
    out.max = to_c_value(value.max);
    return out;
}

uasset_tagged_box_sphere_bounds_value to_c_value(const DecodedBoxSphereBounds& value) noexcept {
    uasset_tagged_box_sphere_bounds_value out{};
    out.kind = value.high_precision != 0U ? UASSET_TAGGED_BOX_SPHERE_BOUNDS
                                          : UASSET_TAGGED_BOX_SPHERE_BOUNDS3F;
    out.present = value.present;
    out.origin = to_c_value(value.origin);
    out.box_extent = to_c_value(value.box_extent);
    out.sphere_radius.width = value.sphere_radius.width;
    out.sphere_radius.bits = value.sphere_radius.bits;
    return out;
}

DecodedTaggedBox2D to_decoded(const uasset_tagged_box2d_value& value) noexcept {
    DecodedTaggedBox2D out{};
    out.high_precision = value.kind == UASSET_TAGGED_BOX2D ? 1U : 0U;
    out.present = value.present;
    out.min = to_decoded(value.min);
    out.max = to_decoded(value.max);
    return out;
}

DecodedBoxSphereBounds to_decoded(const uasset_tagged_box_sphere_bounds_value& value) noexcept {
    DecodedBoxSphereBounds out{};
    out.high_precision = value.kind == UASSET_TAGGED_BOX_SPHERE_BOUNDS ? 1U : 0U;
    out.present = value.present;
    out.origin = to_decoded(value.origin);
    out.box_extent = to_decoded(value.box_extent);
    out.sphere_radius.width = value.sphere_radius.width;
    out.sphere_radius.bits = value.sphere_radius.bits;
    return out;
}

} // namespace

uasset_status uasset_package_get_tagged_box2d_property(uasset_package* package,
                                                       const uasset_tagged_stream_range* outer,
                                                       uint32_t ordinal,
                                                       uasset_tagged_box2d_value* out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            }
            const ValueResult<DecodedTaggedBox2D> result = read_tagged_box2d_property(
                package->package, translate_tagged_range(*outer), ordinal);
            if (!result) {
                return set_error(error, result.error());
            }
            *out = to_c_value(*result);
            return UASSET_OK;
        },
        GSection, "Unexpected tagged Box2D decode failure");
}

uasset_status uasset_package_set_tagged_box2d_property(uasset_package* package,
                                                       const uasset_tagged_stream_range* outer,
                                                       uint32_t ordinal,
                                                       const uasset_tagged_box2d_value* value,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            }
            if ((value->present & ~(UASSET_TAGGED_BOX2D_MIN | UASSET_TAGGED_BOX2D_MAX)) != 0U ||
                value->present == 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Select one or more Box2D members to replace");
            }
            if (value->kind != UASSET_TAGGED_BOX2D && value->kind != UASSET_TAGGED_BOX2F) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, GUnsupportedKind);
            }
            const Status written = write_tagged_box2d_property(
                package->package, translate_tagged_range(*outer), ordinal, to_decoded(*value));
            if (!written) {
                return set_error(error, written.error());
            }
            return UASSET_OK;
        },
        GSection, "Unexpected tagged Box2D edit failure");
}

uasset_status uasset_package_get_tagged_box_sphere_bounds_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    uasset_tagged_box_sphere_bounds_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            }
            const ValueResult<DecodedBoxSphereBounds> result =
                read_tagged_box_sphere_bounds_property(package->package,
                                                       translate_tagged_range(*outer), ordinal);
            if (!result) {
                return set_error(error, result.error());
            }
            *out = to_c_value(*result);
            return UASSET_OK;
        },
        GSection, "Unexpected tagged box sphere bounds decode failure");
}

uasset_status uasset_package_set_tagged_box_sphere_bounds_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    const uasset_tagged_box_sphere_bounds_value* value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            constexpr uint32_t GAllMembers = UASSET_TAGGED_BOUNDS_ORIGIN |
                                             UASSET_TAGGED_BOUNDS_BOX_EXTENT |
                                             UASSET_TAGGED_BOUNDS_SPHERE_RADIUS;
            if (!package || !outer || !value) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            }
            if ((value->present & ~GAllMembers) != 0U || value->present == 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Select one or more bounds members to replace");
            }
            if (value->kind != UASSET_TAGGED_BOX_SPHERE_BOUNDS &&
                value->kind != UASSET_TAGGED_BOX_SPHERE_BOUNDS3F) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, GUnsupportedKind);
            }
            const Status written = write_tagged_box_sphere_bounds_property(
                package->package, translate_tagged_range(*outer), ordinal,
                value->kind == UASSET_TAGGED_BOX_SPHERE_BOUNDS ? 1U : 0U, to_decoded(*value));
            if (!written) {
                return set_error(error, written.error());
            }
            return UASSET_OK;
        },
        GSection, "Unexpected tagged box sphere bounds edit failure");
}
