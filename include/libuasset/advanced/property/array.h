#ifndef LIBUASSET_ADVANCED_PROPERTY_ARRAY_H
#define LIBUASSET_ADVANCED_PROPERTY_ARRAY_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/numeric.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Exact bytes in a standard array value: signed 32-bit count then bare
 * scalars. Kind is a lu_numeric_kind. Count is bounded to 16,777,216.
 * On error the output is unchanged; error may be NULL. */
LU_API lu_status lu_numeric_array_wire_size(uint32_t kind, uint32_t count, size_t* out_size,
                                            lu_error* error);

/** Decode a caller-known standard array value, not an override record.
 * swapped=0 for little endian, 1 for big endian. Query count with values=NULL
 * and capacity=0; the exact wire length is still validated. Otherwise
 * capacity counts output entries. Outputs remain unchanged on error.
 * Inputs and outputs must not overlap. error may be NULL. */
LU_API lu_status lu_numeric_array_decode(uint32_t kind, uint8_t swapped, const uint8_t* data,
                                         size_t size, lu_numeric_value* values, uint32_t capacity,
                                         uint32_t* out_count, lu_error* error);

/** Encode a standard array value. Each entry must have the stated kind.
 * Size must be exact; values may be NULL only for an empty array. Values and
 * output must not overlap. No output bytes change on error. */
LU_API lu_status lu_numeric_array_encode(uint32_t kind, uint8_t swapped,
                                         const lu_numeric_value* values, uint32_t count,
                                         uint8_t* out, size_t size, lu_error* error);

/** Read an existing standard numeric ArrayProperty by ordinal in a caller
 * verified stream. Kind and byte order come from the tag and package. Unknown,
 * skipped, native, override and no-inner-type encodings are unsupported.
 * Query count/kind with values=NULL and capacity=0. Outputs remain unchanged
 * on error and must not overlap. */
LU_API lu_status lu_package_get_numeric_array(lu_package* package,
                                              const lu_tagged_stream_range* range, uint32_t ordinal,
                                              lu_numeric_value* values, uint32_t capacity,
                                              uint32_t* out_count, uint32_t* out_kind,
                                              lu_error* error);

/** Replace elements without changing kind, count, tag, offsets or surrounding
 * export bytes. Rejects unsupported tags and malformed stored values.
 * No mutation occurs on failure. Use the package writer to persist. */
LU_API lu_status lu_package_set_numeric_array(lu_package* package,
                                              const lu_tagged_stream_range* range, uint32_t ordinal,
                                              uint32_t kind, const lu_numeric_value* values,
                                              uint32_t count, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
