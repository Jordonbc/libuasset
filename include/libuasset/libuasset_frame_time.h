#ifndef LIBUASSET_FRAME_TIME_H
#define LIBUASSET_FRAME_TIME_H

#include "libuasset_tagged.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum lu_frame_time_member {
    LU_FRAME_TIME_FRAME_NUMBER = 1,
    LU_FRAME_TIME_SUB_FRAME = 2
} lu_frame_time_member;

/** Raw FFrameTime members stored in one nested tagged value. Only fields
 * whose presence bits are set are available. No default is inferred.
 * sub_frame_bits is a binary32 IEEE bit pattern, not elapsed seconds. */
typedef struct lu_frame_time_value {
    uint32_t present; /**< Bitwise union of lu_frame_time_member values. */
    int32_t frame_number;
    uint32_t sub_frame_bits;
} lu_frame_time_value;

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
LU_API lu_status lu_package_get_frame_time_property(lu_package* package,
                                                    const lu_tagged_stream_range* outer,
                                                    uint32_t ordinal, lu_frame_time_value* out,
                                                    lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
