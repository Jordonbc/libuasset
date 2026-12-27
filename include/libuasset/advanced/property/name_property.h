// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_NAME_PROPERTY_H
#define LIBUASSET_ADVANCED_PROPERTY_NAME_PROPERTY_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Decode exactly one 8-byte NameProperty value. The package supplies the
 * byte order and the name table; the wire stores a signed int32 index
 * followed by a signed int32 number. Index must refer to an existing name.
 * The number is preserved as stored, not normalized. Out remains unchanged
 * on failure. error may be NULL. */
UASSET_API uasset_status uasset_package_decode_name_value(uasset_package* package,
                                                          const uint8_t* data, size_t size,
                                                          uasset_name_ref* out,
                                                          uasset_error* error);

/** Encode a name reference using the package's stored byte order and existing
 * table. Never adds or renumbers names. Size must be exactly eight bytes.
 * No output bytes change on error. error may be NULL. */
UASSET_API uasset_status uasset_package_encode_name_value(uasset_package* package,
                                                          uasset_name_ref value, uint8_t* out,
                                                          size_t size, uasset_error* error);

/** Read a NameProperty by zero-based ordinal in a caller-verified tagged
 * stream. Mismatched types and skipped, native, unknown or experimental
 * tags are unsupported. No string conversions or nested discovery occur.
 * Out remains unchanged on error. */
UASSET_API uasset_status uasset_package_get_name_property(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal, uasset_name_ref* out,
                                                          uasset_error* error);

/** Replace a NameProperty's reference using an existing name-table entry.
 * The original slot must already be a valid 8-byte NameProperty. The
 * name table and all other export bytes, tag data and offsets stay
 * unchanged. No mutation occurs on failure. Use the package writer to save. */
UASSET_API uasset_status uasset_package_set_name_property(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal, uasset_name_ref value,
                                                          uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
