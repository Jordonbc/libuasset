#ifndef LIBUASSET_ADVANCED_PROPERTY_CONTAINER_VALUES_H
#define LIBUASSET_ADVANCED_PROPERTY_CONTAINER_VALUES_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/value_convert.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decode one tagged Array, Set, Map or Optional property value using a
 * caller-supplied stored type schema.
 *
 * The stored legacy tag for a container carries only shallow inner type names.
 * This entry point resolves those placeholders from stored_schema, including
 * ByteProperty plain-byte versus enum-backed FName encoding, nested container
 * inner types and other legacy type-tree details that cannot be recovered from
 * the tag alone. stored_schema is a normal resolved type descriptor using
 * lu_value_type_desc: its root name must match the stored container type and
 * container child counts/names must match the stored legacy structure at each
 * resolved placeholder. A descriptor without a ByteProperty child describes a
 * plain byte; a ByteProperty with an enum-path child describes an 8-byte FName
 * enum value.
 *
 * Modern complete type trees are already self-describing; for them the schema
 * must still match the root/container names and arity but cannot override the
 * stored type. No value conversion, package mutation or writer behavior is
 * performed. The snapshot preserves exact original wire bytes. Unsupported
 * schema mismatch or unresolved legacy structure returns SCHEMA_UNRESOLVED or
 * the documented decode error without changing out_value. Release success with
 * lu_property_value_release. error may be NULL.
 */
LU_API lu_status lu_package_decode_container_value_with_schema(
    const lu_package* package, const lu_tagged_stream_range* range, uint32_t property_ordinal,
    const lu_value_type_desc* stored_schema, lu_property_value** out_value, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
