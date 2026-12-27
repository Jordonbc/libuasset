// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_BOOL_H
#define LIBUASSET_ADVANCED_PROPERTY_BOOL_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Decode one direct BoolProperty byte (exactly 0 or 1). This is not the
 * four-byte generic archive bool or a tagged header. Doesn't need an endian
 * argument. Out remains unchanged on failure; error may be NULL. */
UASSET_API uasset_status uasset_bool_value_decode(const uint8_t* data, size_t size, uint8_t* out,
                                                  uasset_error* error);

/** Decode one strict four-byte generic archive bool (exactly 0 or 1).
 * This metadata/framing representation is not a BoolProperty value and does
 * not use the direct one-byte Bool encoding. swapped selects package byte order.
 * Out remains unchanged on failure; error may be NULL. */
UASSET_API uasset_status uasset_archive_bool_decode(uint8_t swapped, const uint8_t* data,
                                                    size_t size, uint8_t* out, uasset_error* error);

/** Encode one direct BoolProperty byte. Value must be 0 or 1 and the
 * destination size exactly one. No bytes change on error; error may be NULL. */
UASSET_API uasset_status uasset_bool_value_encode(uint8_t value, uint8_t* out, size_t size,
                                                  uasset_error* error);

/** Encode one strict four-byte generic archive bool (uint32 0 or 1).
 * Value must be 0 or 1, swapped selects byte order, and the destination size
 * must be exactly four bytes. This is metadata/framing encoding, not the
 * zero-byte tagged BoolProperty value or the direct one-byte bool. No output
 * bytes change on error; error may be NULL. */
UASSET_API uasset_status uasset_archive_bool_encode(uint8_t value, uint8_t swapped, uint8_t* out,
                                                    size_t size, uasset_error* error);

/** Read a tagged BoolProperty by zero-based ordinal in a caller-verified
 * stream. Its value is stored in the header, not in a value payload.
 * Skipped, native, unknown/experimental or mismatched types are unsupported;
 * no default bool is guessed for skipped tags. Out is unchanged on error. */
UASSET_API uasset_status uasset_package_get_bool_property(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal, uint8_t* out,
                                                          uasset_error* error);

/** Read the semantic boolean of one decoded BOOL node in a property-value
 * snapshot. Works for tagged BoolProperty roots and direct/nested one-byte
 * Bool members in containers, optionals or structs. A non-BOOL node (including
 * a non-Bool tag carrying the raw BoolTrue flag bit) returns INVALID_ARGUMENT.
 * Out remains unchanged on failure; error may be NULL. */
UASSET_API uasset_status uasset_bool_property_value_get(const uasset_property_value* value,
                                                        uint32_t node_index, uint8_t* out,
                                                        uasset_error* error);

/** Edit a tagged BoolProperty in place. Value must be 0 or 1. Changes only
 * the modern BoolTrue bit or legacy BoolVal byte, with no change to the tag
 * size, export offsets, unrelated flags or surrounding bytes. The original
 * export is unchanged on failure; save the package with the normal writer. */
UASSET_API uasset_status uasset_package_set_bool_property(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal, uint8_t value,
                                                          uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
