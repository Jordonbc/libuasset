// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/frame_time.h>

#include "api/common/c_api_tagged_internal.h"
#include "property/frame_time_codec.h"

namespace {

using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "tagged-frame-time";

uasset_frame_time_value to_c_value(const property_detail::DecodedFrameTime& value) noexcept {
    uasset_frame_time_value out{};
    out.present = value.present;
    out.frame_number = value.frame_number;
    out.sub_frame_bits = value.sub_frame_bits;
    return out;
}

uasset_frame_rate_value to_c_value(const property_detail::DecodedFrameRate& value) noexcept {
    uasset_frame_rate_value out{};
    out.present = value.present;
    out.numerator = value.numerator;
    out.denominator = value.denominator;
    return out;
}

uasset_qualified_frame_time_value
to_c_value(const property_detail::DecodedQualifiedFrameTime& value) noexcept {
    uasset_qualified_frame_time_value out{};
    out.present = value.present;
    out.time = to_c_value(value.time);
    out.rate = to_c_value(value.rate);
    return out;
}

uasset_timecode_value to_c_value(const property_detail::DecodedTimecode& value) noexcept {
    uasset_timecode_value out{};
    out.present = value.present;
    out.hours = value.hours;
    out.minutes = value.minutes;
    out.seconds = value.seconds;
    out.frames = value.frames;
    out.drop_frame = value.drop_frame;
    return out;
}

} // namespace

uasset_status uasset_package_get_frame_time_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* outer,
                                                     uint32_t ordinal, uasset_frame_time_value* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or output", GSection);
            const ValueResult<property_detail::DecodedFrameTime> result =
                property_detail::read_frame_time_property(package->package,
                                                          translate_tagged_range(*outer), ordinal);
            if (!result)
                return set_error(error, result.error());
            *out = to_c_value(*result);
            return UASSET_OK;
        },
        GSection, "Unexpected tagged FrameTime read failure");
}

uasset_status uasset_package_get_frame_rate_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* outer,
                                                     uint32_t ordinal, uasset_frame_rate_value* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or output", GSection);
            const ValueResult<property_detail::DecodedFrameRate> result =
                property_detail::read_frame_rate_property(package->package,
                                                          translate_tagged_range(*outer), ordinal);
            if (!result)
                return set_error(error, result.error());
            *out = to_c_value(*result);
            return UASSET_OK;
        },
        GSection, "Unexpected tagged FrameRate read failure");
}

uasset_status uasset_package_get_qualified_frame_time_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    uasset_qualified_frame_time_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or output", GSection);
            const ValueResult<property_detail::DecodedQualifiedFrameTime> result =
                property_detail::read_qualified_frame_time_property(
                    package->package, translate_tagged_range(*outer), ordinal);
            if (!result)
                return set_error(error, result.error());
            *out = to_c_value(*result);
            return UASSET_OK;
        },
        GSection, "Unexpected tagged QualifiedFrameTime read failure");
}

uasset_status uasset_package_get_timecode_property(uasset_package* package,
                                                   const uasset_tagged_stream_range* outer,
                                                   uint32_t ordinal, uasset_timecode_value* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or output", GSection);
            const ValueResult<property_detail::DecodedTimecode> result =
                property_detail::read_timecode_property(package->package,
                                                        translate_tagged_range(*outer), ordinal);
            if (!result)
                return set_error(error, result.error());
            *out = to_c_value(*result);
            return UASSET_OK;
        },
        GSection, "Unexpected tagged Timecode read failure");
}
