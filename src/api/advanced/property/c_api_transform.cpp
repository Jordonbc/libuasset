// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/transform.h>

#include <cstddef>
#include <cstdint>

#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_geometry_codec.h"

namespace {

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::property_detail;

constexpr const char* GSection = "tagged-transform";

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

uasset_tagged_transform_value to_c_value(const DecodedTaggedTransform& value) noexcept {
    uasset_tagged_transform_value out{};
    out.kind = value.high_precision != 0U ? UASSET_TAGGED_TRANSFORM : UASSET_TAGGED_TRANSFORM3F;
    out.present = value.present;
    out.rotation = to_c_value(value.rotation);
    out.translation = to_c_value(value.translation);
    out.scale3d = to_c_value(value.scale3d);
    return out;
}

} // namespace

uasset_status uasset_package_get_tagged_transform(uasset_package* package,
                                                  const uasset_tagged_stream_range* outer,
                                                  uint32_t property_index,
                                                  uasset_tagged_transform_value* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            }
            const ValueResult<DecodedTaggedTransform> result = read_tagged_transform_property(
                package->package, translate_tagged_range(*outer), property_index);
            if (!result) {
                return set_error(error, result.error());
            }
            *out = to_c_value(*result);
            return UASSET_OK;
        },
        GSection, "Unexpected tagged transform decode failure");
}

uasset_status uasset_package_set_tagged_transform_member(uasset_package* package,
                                                         const uasset_tagged_stream_range* outer,
                                                         uint32_t property_index, uint32_t member,
                                                         const uasset_float_struct_value* value,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            }
            if (member != UASSET_TRANSFORM_ROTATION && member != UASSET_TRANSFORM_TRANSLATION &&
                member != UASSET_TRANSFORM_SCALE3D) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Select one transform member");
            }
            const Status written =
                write_tagged_transform_member(package->package, translate_tagged_range(*outer),
                                              property_index, member, to_decoded(*value));
            if (!written) {
                return set_error(error, written.error());
            }
            return UASSET_OK;
        },
        GSection, "Unexpected tagged transform edit failure");
}
