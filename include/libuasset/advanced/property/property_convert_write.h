// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_PROPERTY_CONVERT_WRITE_H
#define LIBUASSET_ADVANCED_PROPERTY_PROPERTY_CONVERT_WRITE_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/value_convert.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Converts one stored tagged property to a destination leaf property type and
 * atomically rewrites its tag and value.
 *
 * Supported destinations are numeric scalar properties, plain ByteProperty,
 * enum-backed ByteProperty, EnumProperty, NameProperty, StrProperty,
 * Utf8StrProperty and AnsiStrProperty. Source values are converted using the
 * same documented load-time conversion rules as
 * uasset_package_decode_property_value_as_with_options, including caller enum
 * schemas via options. The destination type's complete type tree (or legacy
 * type/enum names) is emitted with the stored property name, array index and
 * property GUID preserved. Conversion warnings are reported on out_converted
 * when non-NULL; release it with uasset_property_value_release.
 *
 * A no-op conversion preserves the exact original tag and value bytes and does
 * not mutate the package. Variable-length rewrites use the proved ordinary
 * UObject tagged-stream edit flow: the export must have authoritative script
 * offsets starting at byte zero, a lazy-object GUID marker ending at the export
 * boundary, and fully reconstructable sibling properties. On any failure the
 * package and out_converted remain unchanged. Name-table and package-table
 * mutation is never performed; required destination FNames must already exist.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_convert_property_value(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_value_type_desc* destination_type, const uasset_value_decode_options* options,
    uasset_property_value** out_converted, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_PROPERTY_CONVERT_WRITE_H */
