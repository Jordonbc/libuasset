#ifndef LIBUASSET_ADVANCED_PROPERTY_FRAME_TIME_H
#define LIBUASSET_ADVANCED_PROPERTY_FRAME_TIME_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum uasset_frame_time_member {
    UASSET_FRAME_TIME_FRAME_NUMBER = 1,
    UASSET_FRAME_TIME_SUB_FRAME = 2
} uasset_frame_time_member;

/** Raw FFrameTime members stored in one nested tagged value. Only fields
 * whose presence bits are set are available. No default is inferred.
 * sub_frame_bits is a binary32 IEEE bit pattern, not elapsed seconds. */
typedef struct uasset_frame_time_value {
    uint32_t present; /**< Bitwise union of uasset_frame_time_member values. */
    int32_t frame_number;
    uint32_t sub_frame_bits;
} uasset_frame_time_value;

/** Bitwise-presence flags for decoded FFrameRate members. */
typedef enum uasset_frame_rate_member {
    UASSET_FRAME_RATE_NUMERATOR = 1,
    UASSET_FRAME_RATE_DENOMINATOR = 2
} uasset_frame_rate_member;

/** Raw FFrameRate members stored in one nested tagged value. */
typedef struct uasset_frame_rate_value {
    uint32_t present; /**< Bitwise union of uasset_frame_rate_member values. */
    uint32_t numerator;
    uint32_t denominator;
} uasset_frame_rate_value;

/** Bitwise-presence flags for decoded FQualifiedFrameTime members. */
typedef enum uasset_qualified_frame_time_member {
    UASSET_QUALIFIED_FRAME_TIME_TIME = 1,
    UASSET_QUALIFIED_FRAME_TIME_RATE = 2
} uasset_qualified_frame_time_member;

/** Decoded FQualifiedFrameTime members. time and rate are meaningful only
 * when their corresponding presence bit is set; nested member presence is
 * retained independently. */
typedef struct uasset_qualified_frame_time_value {
    uint32_t present; /**< Bitwise union of uasset_qualified_frame_time_member values. */
    uasset_frame_time_value time;
    uasset_frame_rate_value rate;
} uasset_qualified_frame_time_value;

/** Bitwise-presence flags for decoded FTimecode members. */
typedef enum uasset_timecode_member {
    UASSET_TIMECODE_HOURS = 1,
    UASSET_TIMECODE_MINUTES = 2,
    UASSET_TIMECODE_SECONDS = 4,
    UASSET_TIMECODE_FRAMES = 8,
    UASSET_TIMECODE_DROP_FRAME = 16
} uasset_timecode_member;

/** Raw FTimecode members stored in one nested tagged value. drop_frame is
 * meaningful only when UASSET_TIMECODE_DROP_FRAME is present. */
typedef struct uasset_timecode_value {
    uint32_t present; /**< Bitwise union of uasset_timecode_member values. */
    int32_t hours;
    int32_t minutes;
    int32_t seconds;
    int32_t frames;
    uint8_t drop_frame;
    uint8_t reserved[3]; /**< Reserved; zeroed by the decoder. */
} uasset_timecode_value;

/** Read one exact stock CoreUObject FrameTime property by zero-based
 * ordinal (excluding the terminator) from an already verified tagged stream.
 * Modern complete-type streams (UE5 >= 1012) and legacy StructProperty tag
 * streams (< 1012) are accepted. Only the native FrameNumber and scalar
 * SubFrame children are interpreted; unknown well-framed children are
 * ignored. Missing/skipped known members have no presence bit.
 *
 * Reads never change package bytes and preserve explicit zero, sign and
 * NaN payload bits. No semantic clamping, default reconstruction, time
 * scaling, version conversion or numeric type conversion is performed.
 * On failure out is unchanged. error may be NULL. */
UASSET_API uasset_status uasset_package_get_frame_time_property(uasset_package* package,
                                                    const uasset_tagged_stream_range* outer,
                                                    uint32_t ordinal, uasset_frame_time_value* out,
                                                    uasset_error* error);

/** Replace one or more existing FrameTime members in place. present selects a
 * nonempty subset of the stored present members; omitted or skipped members
 * cannot be inserted. No tag, length or unrelated bytes change. On failure the
 * package is unchanged. error may be NULL. */
UASSET_API uasset_status uasset_package_set_frame_time_property(uasset_package* package,
                                                    const uasset_tagged_stream_range* outer,
                                                    uint32_t ordinal,
                                                    const uasset_frame_time_value* value,
                                                    uasset_error* error);

/** Read one exact stock CoreUObject FrameRate property by zero-based ordinal
 * (excluding the terminator) from an already verified tagged stream. Modern
 * complete-type and legacy StructProperty tag streams are accepted. Only the
 * UInt32Property Numerator and Denominator children are interpreted; unknown
 * well-framed children are ignored. Missing/skipped members have no presence
 * bit. Out is unchanged on failure. error may be NULL. */
UASSET_API uasset_status uasset_package_get_frame_rate_property(uasset_package* package,
                                                    const uasset_tagged_stream_range* outer,
                                                    uint32_t ordinal, uasset_frame_rate_value* out,
                                                    uasset_error* error);

/** Replace one or more existing FrameRate members in place. present selects a
 * nonempty subset of stored present members; no tag/length changes. On failure
 * the package is unchanged. error may be NULL. */
UASSET_API uasset_status uasset_package_set_frame_rate_property(uasset_package* package,
                                                    const uasset_tagged_stream_range* outer,
                                                    uint32_t ordinal,
                                                    const uasset_frame_rate_value* value,
                                                    uasset_error* error);

/** Read one exact stock CoreUObject QualifiedFrameTime property by zero-based
 * ordinal from a verified tagged stream. Modern and legacy tagged streams are
 * accepted. Only Time (a nested FrameTime tagged struct) and Rate (a nested
 * FrameRate tagged struct) children are interpreted; unknown well-framed
 * children are ignored. Omitted or skipped members have no presence bit and
 * nested members retain their own presence bits; no defaults are inferred.
 * Out is unchanged on failure. error may be NULL. */
UASSET_API uasset_status uasset_package_get_qualified_frame_time_property(uasset_package* package,
                                                              const uasset_tagged_stream_range* outer,
                                                              uint32_t ordinal,
                                                              uasset_qualified_frame_time_value* out,
                                                              uasset_error* error);

/** Replace one or more existing QualifiedFrameTime members in place. present
 * selects a nonempty subset of stored Time/Rate members; nested member present
 * masks select replacements within each selected child. No tag/length changes.
 * On failure the package is unchanged. error may be NULL. */
UASSET_API uasset_status uasset_package_set_qualified_frame_time_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    const uasset_qualified_frame_time_value* value, uasset_error* error);

/** Read one exact stock CoreUObject Timecode property by zero-based ordinal
 * from a verified tagged stream. Modern and legacy tagged streams are accepted.
 * Only IntProperty Hours, Minutes, Seconds, Frames and tagged BoolProperty
 * bDropFrame children are interpreted; unknown well-framed children are
 * ignored. Missing/skipped members have no presence bit. Raw signed fields and
 * the boolean are preserved without range, wrap or frame-rate normalization.
 * Out is unchanged on failure. error may be NULL. */
UASSET_API uasset_status uasset_package_get_timecode_property(uasset_package* package,
                                                  const uasset_tagged_stream_range* outer,
                                                  uint32_t ordinal, uasset_timecode_value* out,
                                                  uasset_error* error);

/** Replace one or more existing Timecode members in place, including the
 * inline bDropFrame boolean. present selects a nonempty subset of stored
 * present members; omitted or skipped members cannot be inserted. No tag,
 * length or unrelated bytes change. On failure the package is unchanged.
 * error may be NULL. */
UASSET_API uasset_status uasset_package_set_timecode_property(uasset_package* package,
                                                  const uasset_tagged_stream_range* outer,
                                                  uint32_t ordinal, const uasset_timecode_value* value,
                                                  uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
