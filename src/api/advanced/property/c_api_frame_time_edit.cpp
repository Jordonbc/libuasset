// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/frame_time.h>

#include "api/common/c_api_tagged_internal.h"
#include "property/frame_time_codec.h"

namespace {

using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "tagged-frame-time";
constexpr uint32_t GTimecodeMembers = UASSET_TIMECODE_HOURS | UASSET_TIMECODE_MINUTES |
                                      UASSET_TIMECODE_SECONDS | UASSET_TIMECODE_FRAMES |
                                      UASSET_TIMECODE_DROP_FRAME;
constexpr uint32_t GQualifiedMembers =
    UASSET_QUALIFIED_FRAME_TIME_TIME | UASSET_QUALIFIED_FRAME_TIME_RATE;

property_detail::DecodedFrameTime to_decoded(const uasset_frame_time_value& value) noexcept {
    property_detail::DecodedFrameTime out{};
    out.present = value.present;
    out.frame_number = value.frame_number;
    out.sub_frame_bits = value.sub_frame_bits;
    return out;
}

property_detail::DecodedFrameRate to_decoded(const uasset_frame_rate_value& value) noexcept {
    property_detail::DecodedFrameRate out{};
    out.present = value.present;
    out.numerator = value.numerator;
    out.denominator = value.denominator;
    return out;
}

property_detail::DecodedQualifiedFrameTime
to_decoded(const uasset_qualified_frame_time_value& value) noexcept {
    property_detail::DecodedQualifiedFrameTime out{};
    out.present = value.present;
    out.time = to_decoded(value.time);
    out.rate = to_decoded(value.rate);
    return out;
}

property_detail::DecodedTimecode to_decoded(const uasset_timecode_value& value) noexcept {
    property_detail::DecodedTimecode out{};
    out.present = value.present;
    out.hours = value.hours;
    out.minutes = value.minutes;
    out.seconds = value.seconds;
    out.frames = value.frames;
    out.drop_frame = value.drop_frame;
    return out;
}

} // namespace

uasset_status uasset_package_set_frame_time_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* outer,
                                                     uint32_t ordinal,
                                                     const uasset_frame_time_value* value,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value || value->present == 0U)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or value", GSection);
            const Status written = property_detail::write_frame_time_property(
                package->package, translate_tagged_range(*outer), ordinal, to_decoded(*value));
            if (!written)
                return set_error(error, written.error());
            return UASSET_OK;
        },
        GSection, "Unexpected tagged FrameTime edit failure");
}

uasset_status uasset_package_set_frame_rate_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* outer,
                                                     uint32_t ordinal,
                                                     const uasset_frame_rate_value* value,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value || value->present == 0U)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or value", GSection);
            const Status written = property_detail::write_frame_rate_property(
                package->package, translate_tagged_range(*outer), ordinal, to_decoded(*value));
            if (!written)
                return set_error(error, written.error());
            return UASSET_OK;
        },
        GSection, "Unexpected tagged FrameRate edit failure");
}

uasset_status uasset_package_set_timecode_property(uasset_package* package,
                                                   const uasset_tagged_stream_range* outer,
                                                   uint32_t ordinal,
                                                   const uasset_timecode_value* value,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value || value->present == 0U || value->drop_frame > 1U ||
                (value->present & ~GTimecodeMembers) != 0U)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or value", GSection);
            const Status written = property_detail::write_timecode_property(
                package->package, translate_tagged_range(*outer), ordinal, to_decoded(*value));
            if (!written)
                return set_error(error, written.error());
            return UASSET_OK;
        },
        GSection, "Unexpected tagged Timecode edit failure");
}

uasset_status uasset_package_set_qualified_frame_time_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    const uasset_qualified_frame_time_value* value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value || value->present == 0U)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or value", GSection);
            if ((value->present & ~GQualifiedMembers) != 0U)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Unknown QualifiedFrameTime member mask", GSection);
            const Status written = property_detail::write_qualified_frame_time_property(
                package->package, translate_tagged_range(*outer), ordinal, to_decoded(*value));
            if (!written)
                return set_error(error, written.error());
            return UASSET_OK;
        },
        GSection, "Unexpected tagged QualifiedFrameTime edit failure");
}
