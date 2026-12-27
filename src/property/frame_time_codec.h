// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include "core/error.h"
#include "package/package.h"
#include "property/typed_property_access.h"

namespace libuasset::property_detail {

/** Presence bit for a stored FFrameTime FrameNumber member. */
inline constexpr std::uint32_t GFrameTimeFrameNumber = 1U << 0;
/** Presence bit for a stored FFrameTime SubFrame member. */
inline constexpr std::uint32_t GFrameTimeSubFrame = 1U << 1;

/** Private decoded stock FFrameTime members. */
struct DecodedFrameTime {
    std::uint32_t present = 0U;
    std::int32_t frame_number = 0;
    std::uint32_t sub_frame_bits = 0U;
};

/** Presence bit for a stored FFrameRate Numerator member. */
inline constexpr std::uint32_t GFrameRateNumerator = 1U << 0;
/** Presence bit for a stored FFrameRate Denominator member. */
inline constexpr std::uint32_t GFrameRateDenominator = 1U << 1;

/** Private decoded stock FFrameRate members. */
struct DecodedFrameRate {
    std::uint32_t present = 0U;
    std::uint32_t numerator = 0U;
    std::uint32_t denominator = 0U;
};

/** Presence bit for a stored FQualifiedFrameTime Time member. */
inline constexpr std::uint32_t GQualifiedFrameTimeTime = 1U << 0;
/** Presence bit for a stored FQualifiedFrameTime Rate member. */
inline constexpr std::uint32_t GQualifiedFrameTimeRate = 1U << 1;

/** Private decoded stock FQualifiedFrameTime members. */
struct DecodedQualifiedFrameTime {
    std::uint32_t present = 0U;
    DecodedFrameTime time;
    DecodedFrameRate rate;
};

/** Presence bit for a stored FTimecode Hours member. */
inline constexpr std::uint32_t GTimecodeHours = 1U << 0;
/** Presence bit for a stored FTimecode Minutes member. */
inline constexpr std::uint32_t GTimecodeMinutes = 1U << 1;
/** Presence bit for a stored FTimecode Seconds member. */
inline constexpr std::uint32_t GTimecodeSeconds = 1U << 2;
/** Presence bit for a stored FTimecode Frames member. */
inline constexpr std::uint32_t GTimecodeFrames = 1U << 3;
/** Presence bit for a stored FTimecode bDropFrame member. */
inline constexpr std::uint32_t GTimecodeDropFrame = 1U << 4;

/** Private decoded stock FTimecode members. */
struct DecodedTimecode {
    std::uint32_t present = 0U;
    std::int32_t hours = 0;
    std::int32_t minutes = 0;
    std::int32_t seconds = 0;
    std::int32_t frames = 0;
    std::uint8_t drop_frame = 0U;
};

/**
 * Reads one exact stock CoreUObject FrameTime property by zero-based ordinal.
 *
 * @param package Source package supplying tags, names and byte order.
 * @param outer Private caller-declared tagged stream range.
 * @param ordinal Zero-based property ordinal excluding the terminator.
 * @return Decoded members or an internal error.
 */
ValueResult<DecodedFrameTime>
read_frame_time_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal);

/** Reads one exact stock CoreUObject FrameRate property by zero-based ordinal. */
ValueResult<DecodedFrameRate>
read_frame_rate_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal);

/** Reads one exact stock CoreUObject QualifiedFrameTime property by zero-based ordinal. */
ValueResult<DecodedQualifiedFrameTime> read_qualified_frame_time_property(const Package& package,
                                                                          PropertyStreamRange outer,
                                                                          std::uint32_t ordinal);

/** Reads one exact stock CoreUObject Timecode property by zero-based ordinal. */
ValueResult<DecodedTimecode>
read_timecode_property(const Package& package, PropertyStreamRange outer, std::uint32_t ordinal);

/** Replaces existing FrameTime members in place without changing framing. */
Status write_frame_time_property(Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                                 const DecodedFrameTime& value);

/** Replaces existing FrameRate members in place without changing framing. */
Status write_frame_rate_property(Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                                 const DecodedFrameRate& value);

/** Replaces existing QualifiedFrameTime members in place without changing framing. */
Status write_qualified_frame_time_property(Package& package, PropertyStreamRange outer,
                                           std::uint32_t ordinal,
                                           const DecodedQualifiedFrameTime& value);

/** Replaces existing Timecode members in place without changing framing. */
Status write_timecode_property(Package& package, PropertyStreamRange outer, std::uint32_t ordinal,
                               const DecodedTimecode& value);

} // namespace libuasset::property_detail
