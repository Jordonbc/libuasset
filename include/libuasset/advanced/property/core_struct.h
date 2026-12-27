// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_CORE_STRUCT_H
#define LIBUASSET_ADVANCED_PROPERTY_CORE_STRUCT_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Native UE structs whose complete value-region layout is independent of the
 * LWC version. Use the reflected type, never the payload size, to select a kind.
 * This is not a decoder for a StructProperty tag or a nested tagged stream. */
typedef enum uasset_core_struct_kind {
    UASSET_CORE_GUID = 1,         /**< FGuid: four uint32 words A, B, C, D. */
    UASSET_CORE_COLOR = 2,        /**< FColor: one packed DWColor word, not portable RGBA. */
    UASSET_CORE_DATETIME = 3,     /**< FDateTime: signed 64-bit ticks, no calendar conversion. */
    UASSET_CORE_TIMESPAN = 4,     /**< FTimespan: signed 64-bit ticks. */
    UASSET_CORE_FRAME_NUMBER = 5, /**< FFrameNumber: one signed 32-bit number. */
    UASSET_CORE_INT_POINT = 6,    /**< FIntPoint: signed X, Y. */
    UASSET_CORE_INT_VECTOR = 7,   /**< FIntVector: signed X, Y, Z. */
    UASSET_CORE_INT_VECTOR4 = 8   /**< FIntVector4: signed X, Y, Z, W. */
} uasset_core_struct_kind;

/** Native value; only the member designated by kind is meaningful. No struct
 * padding is read or written to the wire. For coordinates, unused entries are
 * ignored on encode and zero on decode. This is NOT a wire representation. */
typedef struct uasset_core_struct_value {
    uint32_t kind;
    union {
        uint32_t guid_words[4]; /**< A, B, C, D for UASSET_CORE_GUID. */
        uint32_t packed_color;  /**< One whole packed word for UASSET_CORE_COLOR. */
        int64_t ticks;          /**< Ticks for UASSET_CORE_DATETIME and UASSET_CORE_TIMESPAN. */
        int32_t frame_number;   /**< Frame value for UASSET_CORE_FRAME_NUMBER. */
        int32_t coordinates[4]; /**< X, Y[, Z[, W]] for the three integral coordinate kinds. */
    } value;
} uasset_core_struct_value;

/** Exact number of wire bytes for kind; zero for an unsupported kind. */
UASSET_API size_t uasset_core_struct_wire_size(uint32_t kind);

/** Decode an exact, already bounded value region. swapped=0 for little-endian,
 * 1 for big-endian. Input/output may be unaligned on the wire. On error out
 * remains unchanged. Invalid kind, pointers or byte-order flag: INVALID_ARGUMENT;
 * wrong input length: MALFORMED_PROPERTY. error is optional. */
UASSET_API uasset_status uasset_core_struct_decode(uint32_t kind, uint8_t swapped,
                                                   const uint8_t* data, size_t size,
                                                   uasset_core_struct_value* out,
                                                   uasset_error* error);

/** Write exactly one native value, preserving integer bit patterns. The caller
 * supplies the exact wire size; out need not be aligned. Invalid kind,
 * pointers, byte-order flag or output length: INVALID_ARGUMENT, with no bytes
 * written. error is optional. No allocation, schema inference or version guessing. */
UASSET_API uasset_status uasset_core_struct_encode(const uasset_core_struct_value* value,
                                                   uint8_t swapped, uint8_t* out, size_t size,
                                                   uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
