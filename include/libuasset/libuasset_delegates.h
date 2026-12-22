#ifndef LIBUASSET_DELEGATES_H
#define LIBUASSET_DELEGATES_H

#include "libuasset.h"
#include "libuasset_tagged.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decoded FScriptDelegate record.
 *
 * The bound object is a four-byte package index (0 is unbound) and the
 * function is an eight-byte FName reference (None is no function). Dynamic
 * delegate payload bytes require the delegate signature schema and are not
 * guessed: a record with payload returns LU_ERROR_SCHEMA_UNRESOLVED and out
 * remains unchanged.
 */
typedef struct lu_script_delegate_value {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored signed package index; 0 means unbound. */
    int32_t package_index;
    /** Classification in the package tables, or LU_REFERENCE_INVALID. */
    lu_reference_kind reference_kind;
    /** Zero-based export/import table index, or -1 for null. */
    int32_t table_index;
    /** Stored function FName reference. */
    lu_name_ref function_name;
    /** Nonzero when the record has no target and function None. */
    uint8_t is_unbound;
    /** Nonzero when the v262 bHasPayload bool was present on the wire. */
    uint8_t has_payload_marker;
    /** Stored v262 bHasPayload value (always 0 on success). */
    uint8_t payload_marker;
    /** Nonzero when the compact v263 function name had a payload suffix. */
    uint8_t compact_payload_suffix;
} lu_script_delegate_value;

/** Opaque ordered multicast delegate invocation list. */
typedef struct lu_delegate_list_value lu_delegate_list_value;

/**
 * Decode one bounded FScriptDelegate value.
 *
 * The package's FortniteMain custom version selects the record framing:
 * before 262 no payload marker, exactly 262 a four-byte bHasPayload bool,
 * and 263+ a literal "[bHasPayload]" suffix in the function FName string.
 * Byte-swapping follows the package. The input must be consumed exactly.
 * A record carrying schema-dependent payload bytes fails with
 * LU_ERROR_SCHEMA_UNRESOLVED. Out is unchanged on error. error may be NULL.
 */
LU_API lu_status lu_package_decode_script_delegate(lu_package* package, const uint8_t* data,
                                                   size_t size,
                                                   lu_script_delegate_value* out,
                                                   lu_error* error);

/** Read one plain DelegateProperty record by ordinal in a caller-verified
 * tagged stream. Modern and legacy tag generations are accepted. */
LU_API lu_status lu_package_get_delegate_property(lu_package* package,
                                                  const lu_tagged_stream_range* range,
                                                  uint32_t ordinal,
                                                  lu_script_delegate_value* out,
                                                  lu_error* error);

/**
 * Decode one bounded inline or sparse multicast delegate value.
 *
 * The wire form is identical for both: a non-negative int32 invocation
 * count followed by that many ordered FScriptDelegate records. Negative
 * counts, trailing bytes and schema-dependent payload records are rejected.
 * A zero count is an empty list. On success release the returned list with
 * lu_delegate_list_release; out_list is unchanged on error. error may be NULL.
 */
LU_API lu_status lu_package_decode_multicast_delegate(lu_package* package, const uint8_t* data,
                                                      size_t size,
                                                      lu_delegate_list_value** out_list,
                                                      lu_error* error);

/** Read one plain MulticastInline/InlineSparse delegate property value by
 * ordinal in a caller-verified tagged stream. */
LU_API lu_status lu_package_get_multicast_delegate_property(
    lu_package* package, const lu_tagged_stream_range* range, uint32_t ordinal,
    lu_delegate_list_value** out_list, lu_error* error);

/** Number of ordered invocation records in a decoded multicast value. */
LU_API uint32_t lu_delegate_list_count(const lu_delegate_list_value* list);

/** Copy one stored invocation record. out is unchanged on error. */
LU_API lu_status lu_delegate_list_get(const lu_delegate_list_value* list, uint32_t index,
                                      lu_script_delegate_value* out, lu_error* error);

/** Release a decoded multicast list. NULL is accepted. */
LU_API void lu_delegate_list_release(lu_delegate_list_value* list);

#ifdef __cplusplus
}
#endif
#endif
