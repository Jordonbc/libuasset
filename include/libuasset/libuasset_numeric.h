#ifndef LIBUASSET_NUMERIC_PROPERTIES_H
#define LIBUASSET_NUMERIC_PROPERTIES_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Exact fixed-width tagged property types; no implicit numeric conversions. */
typedef enum lu_numeric_kind {
    LU_NUMERIC_INT8 = 1,
    LU_NUMERIC_INT16,
    LU_NUMERIC_INT32,
    LU_NUMERIC_INT64,
    LU_NUMERIC_UINT16,
    LU_NUMERIC_UINT32,
    LU_NUMERIC_UINT64,
    LU_NUMERIC_FLOAT,
    LU_NUMERIC_DOUBLE
} lu_numeric_kind;

/** Stored value. Only the member selected by kind is meaningful. Floating point
 * values have their original IEEE-754 bits, including negative zero and NaN payloads. */
typedef struct lu_numeric_value {
    uint32_t kind;
    union {
        int8_t i8;
        int16_t i16;
        int32_t i32;
        int64_t i64;
        uint16_t u16;
        uint32_t u32;
        uint64_t u64;
        float f32;
        double f64;
    } value;
} lu_numeric_value;

/** A caller-identified tagged stream in one export. No searching for tags in
 * native/opaque data is performed. offset is relative to the export payload;
 * length must include exactly the tagged stream including its None terminator.
 * Set class_stream to 1 only for a root class stream, otherwise 0. Use the
 * export's script serialization offsets when they bound the tagged stream. */
typedef struct lu_tagged_stream_range {
    uint64_t offset;
    uint64_t length;
    uint32_t export_index;
    uint8_t class_stream;
} lu_tagged_stream_range;

/** Decode exactly one known scalar value (also usable for direct container
 * elements). swapped=0 for little endian, 1 for big endian. No tag is consumed.
 * On failure, out is unchanged. Unknown kind or invalid argument: INVALID_ARGUMENT;
 * wrong wire size: MALFORMED_PROPERTY. error may be NULL. */
LU_API lu_status lu_numeric_decode(uint32_t kind, uint8_t swapped, const uint8_t* data, size_t size,
                                   lu_numeric_value* out, lu_error* error);

/** Encode the selected member of value to exactly its wire width. swapped is 0
 * (little endian) or 1 (big endian). On any error no output bytes are changed.
 * The destination size must be the exact width. error may be NULL. */
LU_API lu_status lu_numeric_encode(const lu_numeric_value* value, uint8_t swapped, uint8_t* out,
                                   size_t size, lu_error* error);

/** Decode a tagged scalar by zero-based ordinal (excluding the terminator) in
 * the specified stream. Dispatches on the stored type, not the tag's Size.
 * Unknown, skipped or native/opaque values return UNSUPPORTED_OPERATION. */
LU_API lu_status lu_package_get_numeric_property(lu_package* package,
                                                 const lu_tagged_stream_range* range,
                                                 uint32_t property_index, lu_numeric_value* out,
                                                 lu_error* error);

/** Modify one existing numeric property. The supplied kind must match the
 * on-disk type exactly. No tags are inserted, no payload size or offsets are
 * changed, and all bytes outside the selected value are preserved. No mutation
 * occurs on failure. Persist the package with the normal package writer. */
LU_API lu_status lu_package_set_numeric_property(lu_package* package,
                                                 const lu_tagged_stream_range* range,
                                                 uint32_t property_index,
                                                 const lu_numeric_value* value, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
