// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_DELEGATES_H
#define LIBUASSET_ADVANCED_PROPERTY_DELEGATES_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Caller-defined decoded delegate payload semantic result.
 *
 * schema_kind and scalar are caller-defined semantic descriptors; text is an
 * optional owned text value. Only meaningful when the delegate record has a
 * payload and a payload hook was supplied.
 */
typedef struct uasset_delegate_payload_value {
    /** Size of this structure in bytes, set by the library before the callback. */
    uint32_t struct_size;
    /** Caller-defined nonzero schema identifier for the payload. */
    uint32_t schema_kind;
    /** Caller-defined scalar semantic value for the payload. */
    uint64_t scalar;
    /** Optional owned NUL-terminated text; library adopts malloc-compatible data. */
    uasset_string text;
} uasset_delegate_payload_value;

/**
 * Callback decoding schema-dependent dynamic delegate payload bytes.
 *
 * The callback receives the remaining bytes at the payload position and must
 * set consumed to the exact positive or zero number of bytes consumed (at
 * most available_size) and fill out_value. text.data, when set, must be
 * malloc-compatible because the library releases it with uasset_string_release;
 * on error it is also released by the library. The callback must not throw.
 * error may be NULL.
 */
typedef uasset_status (*uasset_delegate_payload_decoder)(void* user_data, const uint8_t* data,
                                                         size_t available_size,
                                                         uasset_delegate_payload_value* out_value,
                                                         size_t* consumed, uasset_error* error);

/** Caller-supplied dynamic delegate payload schema hook. */
typedef struct uasset_delegate_payload_hook {
    /** Size of this structure in bytes, set by the caller (0 or sizeof). */
    uint32_t struct_size;
    /** Opaque caller pointer passed unchanged to decode; lifetime caller-owned. */
    void* user_data;
    /** Required callback when this hook is supplied. */
    uasset_delegate_payload_decoder decode;
} uasset_delegate_payload_hook;

/**
 * Decoded FScriptDelegate record.
 *
 * The bound object is a four-byte package index (0 is unbound) and the
 * function is an eight-byte FName reference (None is no function). A record
 * with dynamic payload bytes is decoded by the built-in schema-derived direct
 * binary codec when no payload hook is supplied; a supplied hook overrides
 * payload decoding. An unsupported or unknown payload schema fails with
 * UASSET_ERROR_SCHEMA_UNRESOLVED without skipping the bytes and leaves out
 * unchanged. With a hook payload_text owns malloc-compatible memory and must be
 * released with uasset_script_delegate_value_release (or it is released by list
 * destruction for list entries).
 */
typedef struct uasset_script_delegate_value {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored signed package index; 0 means unbound. */
    int32_t package_index;
    /** Classification in the package tables, or UASSET_REFERENCE_INVALID. */
    uasset_reference_kind reference_kind;
    /** Zero-based export/import table index, or -1 for null. */
    int32_t table_index;
    /** Stored function FName reference. */
    uasset_name_ref function_name;
    /** Nonzero when the record has no target and function None. */
    uint8_t is_unbound;
    /** Nonzero when the v262 bHasPayload bool was present on the wire. */
    uint8_t has_payload_marker;
    /** Stored v262 bHasPayload value. */
    uint8_t payload_marker;
    /** Nonzero when the compact v263 function name had a payload suffix. */
    uint8_t compact_payload_suffix;
    /** Nonzero when a payload was present and decoded through a hook. */
    uint8_t has_payload;
    /** Nonzero when the record carried a payload whose bytes consumed 0. */
    uint8_t reserved0;
    /** Nonzero when no function name or no valid target makes the entry compactable. */
    uint8_t is_compactable;
    /** Nonzero when FunctionName is not None. */
    uint8_t has_function_name;
    /** Caller semantic schema kind from the payload hook. */
    uint32_t payload_schema_kind;
    /** Caller semantic scalar from the payload hook. */
    uint64_t payload_scalar;
    /** Payload byte offset relative to the FScriptDelegate record start, or 0. */
    uint64_t payload_offset;
    /** Exact consumed payload byte count when has_payload is nonzero, or 0. */
    uint64_t payload_size;
    /** Owned optional decoded payload text; release with value release. */
    uasset_string payload_text;
} uasset_script_delegate_value;

/** Release owned payload text inside one standalone delegate value and zero it. */
UASSET_API void uasset_script_delegate_value_release(uasset_script_delegate_value* value);

/** Opaque ordered multicast delegate invocation list. */
typedef struct uasset_delegate_list_value uasset_delegate_list_value;

/**
 * Decode one bounded FScriptDelegate value.
 *
 * The package's FortniteMain custom version selects the record framing:
 * before 262 no payload marker, exactly 262 a four-byte bHasPayload bool,
 * and 263+ a literal "[bHasPayload]" suffix in the function FName string.
 * Byte-swapping follows the package. The input must be consumed exactly.
 * payload_hook may be NULL: built-in schema-derived payload decoding is then
 * used, and unsupported payload schemas fail with UASSET_ERROR_SCHEMA_UNRESOLVED
 * rather than skipping bytes. On success consumed receives the
 * exact encoded record size; out is unchanged on error. Callers must release
 * out with uasset_script_delegate_value_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_script_delegate(
    uasset_package* package, const uint8_t* data, size_t size,
    const uasset_delegate_payload_hook* payload_hook, uasset_script_delegate_value* out,
    size_t* consumed, uasset_error* error);

/** Read one plain DelegateProperty record by ordinal in a caller-verified
 * tagged stream. Modern and legacy tag generations are accepted. */
UASSET_API uasset_status uasset_package_get_delegate_property(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_delegate_payload_hook* payload_hook, uasset_script_delegate_value* out,
    uasset_error* error);

/**
 * Decode one bounded inline or sparse multicast delegate value.
 *
 * The wire form is identical for both: a non-negative int32 invocation
 * count followed by that many ordered FScriptDelegate records. Negative
 * counts, trailing bytes and unsupported schema-dependent payload records are
 * rejected; payload_hook NULL selects built-in schema-derived decoding. After
 * reading, compactable records (no function name or a
 * null target) are removed while preserving the order of the remaining
 * records per the load-time multicast compaction rule; removed records'
 * hook-owned payload text is released before erasure. A zero count or a list
 * containing only compactable records yields an empty list. On success release
 * the returned list with uasset_delegate_list_release; out_list is unchanged on
 * error.
 */
UASSET_API uasset_status uasset_package_decode_multicast_delegate(
    uasset_package* package, const uint8_t* data, size_t size,
    const uasset_delegate_payload_hook* payload_hook, uasset_delegate_list_value** out_list,
    uasset_error* error);

/** Read one plain MulticastInline/InlineSparse delegate property value by
 * ordinal in a caller-verified tagged stream. */
UASSET_API uasset_status uasset_package_get_multicast_delegate_property(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_delegate_payload_hook* payload_hook, uasset_delegate_list_value** out_list,
    uasset_error* error);

/** Number of ordered invocation records in a decoded multicast value. */
UASSET_API uint32_t uasset_delegate_list_count(const uasset_delegate_list_value* list);

/**
 * Borrow one stored invocation record. The pointer and its payload_text remain
 * valid until the list is released; do not call value release on it.
 * out is unchanged on error.
 */
UASSET_API uasset_status uasset_delegate_list_get(const uasset_delegate_list_value* list,
                                                  uint32_t index,
                                                  const uasset_script_delegate_value** out,
                                                  uasset_error* error);

/** Release a decoded multicast list and all entry payload texts. NULL accepted. */
UASSET_API void uasset_delegate_list_release(uasset_delegate_list_value* list);

/**
 * Caller description of one FScriptDelegate value to serialize.
 *
 * package_index is a stored package index (0 = unbound). function_name is an
 * existing package FName reference; has_function_name must agree with whether
 * the name is None. payload_present selects payload bytes supplied by the
 * caller's own dynamic-delegate schema; payload bytes have no length prefix.
 * The stored FortniteMain delegate-payload version selects v<262 framing,
 * the v262 four-byte marker, or the v263+ function-name suffix convention.
 * No name-table entries are created.
 */
typedef struct uasset_script_delegate_spec {
    /** Size of this structure in bytes, 0 or sizeof(uasset_script_delegate_spec). */
    uint32_t struct_size;
    /** Stored package index; 0 means unbound. */
    int32_t package_index;
    /** Stored function FName reference. */
    uasset_name_ref function_name;
    /** Nonzero when function_name carries a stored function name. */
    uint8_t has_function_name;
    /** Nonzero when caller-supplied payload bytes follow the delegate fields. */
    uint8_t payload_present;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Caller-owned payload bytes; required when payload_size is nonzero. */
    const uint8_t* payload;
    /** Payload byte count; may be zero when a payload marker/suffix is present. */
    size_t payload_size;
} uasset_script_delegate_spec;

/** Ordered multicast delegate invocation list to serialize. */
typedef struct uasset_multicast_delegate_spec {
    /** Size of this structure in bytes, 0 or sizeof(uasset_multicast_delegate_spec). */
    uint32_t struct_size;
    /** Contiguous invocation descriptions; may be NULL when entry_count is 0. */
    const uasset_script_delegate_spec* entries;
    /** Number of input invocation descriptions before save-side compaction. */
    uint32_t entry_count;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_multicast_delegate_spec;

/**
 * Encode one FScriptDelegate wire record.
 *
 * Uses the package's stored byte order and FortniteMain delegate version.
 * Payload bytes are accepted only where the version provides a payload
 * marker/suffix and the caller owns their schema; v263+ requires an existing
 * function FName whose string already ends in the literal payload suffix.
 * Outputs are allocated with malloc-compatible storage; release out_data with
 * uasset_buffer_release. On error both outputs remain unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_script_delegate(
    const uasset_package* package, const uasset_script_delegate_spec* value, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Encode one inline or sparse multicast delegate value.
 *
 * The shared wire layout is a nonnegative int32 invocation count followed by
 * FScriptDelegate records. Save-side compaction removes compactable entries
 * (null target object or None function name) while preserving the order of
 * surviving entries, per specification 12.3 section 2.2. Entry count is bound
 * by the package container limit and int32 range. Outputs are allocated with
 * malloc-compatible storage; release out_data with uasset_buffer_release. On error
 * both outputs remain unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_multicast_delegate(
    const uasset_package* package, const uasset_multicast_delegate_spec* value, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * One descriptor in a dynamic delegate payload schema descriptor array.
 *
 * field_name is the parameter name, property_type_name is the property class
 * name (for example IntProperty or StructProperty), and extended_type_name is
 * the supplementary type path or None for simple types. Inner descriptors hold
 * container inner fields (one for array/set/optional, two key/value for map,
 * both with field_name None; empty otherwise).
 */
typedef struct uasset_delegate_payload_field_desc {
    /** Size of this structure in bytes, 0 or sizeof(uasset_delegate_payload_field_desc). */
    uint32_t struct_size;
    /** Parameter FName reference. */
    uasset_name_ref field_name;
    /** Property type/class name FName reference. */
    uasset_name_ref property_type_name;
    /** Supplementary type path FName reference, or None. */
    uasset_name_ref extended_type_name;
    /** Number of recursive inner descriptors. */
    uint32_t inner_count;
    /** Contiguous inner descriptors; may be NULL when inner_count is 0. */
    const struct uasset_delegate_payload_field_desc* inner_fields;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_delegate_payload_field_desc;

/**
 * Caller description of one dynamic delegate payload field to encode.
 *
 * value_wire holds the ordinary direct binary serialization of this field with
 * no tag or length prefix; inner descriptors describe container inner fields
 * and have no value_wire of their own. The built-in encoder validates every
 * type name and value wire before emitting the descriptor array and binary
 * payload data; unknown type names are rejected with
 * UASSET_ERROR_SCHEMA_UNRESOLVED. Payload-bearing delegates are never silently
 * skipped: decoding an unsupported payload fails rather than draining bytes.
 */
typedef struct uasset_delegate_payload_encode_desc {
    /** Size of this structure in bytes, 0 or sizeof(uasset_delegate_payload_encode_desc). */
    uint32_t struct_size;
    /** Top-level payload field descriptors. */
    const uasset_delegate_payload_field_desc* fields;
    /** Number of top-level payload fields. */
    uint32_t field_count;
    /** Direct binary value wire bytes for each top-level field. */
    const uint8_t* const* value_wires;
    /** Exact length of each top-level value wire. */
    const size_t* value_sizes;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_delegate_payload_encode_desc;

/**
 * Encode one dynamic delegate payload from schema descriptors and field wires.
 *
 * Emits the schema descriptor array followed by the binary field data in
 * schema field order with no length prefix. The result can be supplied as
 * uasset_script_delegate_spec.payload for versions 262 and later. Uses the
 * package name table and byte order; outputs are allocated with
 * malloc-compatible storage and released with uasset_buffer_release. On error
 * both outputs remain unchanged.
 *
 * @param package Non-NULL package handle supplying byte order and names.
 * @param desc Non-NULL payload schema descriptors and field wires.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_encode_delegate_payload(
    const uasset_package* package, const uasset_delegate_payload_encode_desc* desc,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Decode one standalone dynamic delegate payload (descriptor array followed by
 * binary field data, no length prefix) into a property value snapshot.
 *
 * Unknown property type names or unresolvable non-core struct schemas fail with
 * UASSET_ERROR_SCHEMA_UNRESOLVED; payload bytes are never skipped or drained.
 * The input must be consumed exactly.
 *
 * @param package Non-NULL package handle supplying byte order and names.
 * @param data Pointer to payload bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out_value Required output receiving the owned value on success.
 * @param consumed Required output receiving the exact bytes consumed.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_decode_delegate_payload(const uasset_package* package,
                                                                const uint8_t* data, size_t size,
                                                                uasset_property_value** out_value,
                                                                size_t* consumed,
                                                                uasset_error* error);

/**
 * Decode the dynamic delegate payload of one plain tagged DelegateProperty.
 *
 * Rejects records with no payload, payload-bearing records that cannot be
 * decoded through the built-in schema, and trailing bytes. Release success
 * with uasset_property_value_release; output is unchanged on error.
 *
 * @param package Non-NULL package handle.
 * @param range Non-NULL tagged property stream range containing the delegate.
 * @param ordinal Zero-based delegate ordinal inside the tagged frame.
 * @param out_value Required output receiving the owned value on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_get_delegate_property_payload(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    uasset_property_value** out_value, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
