// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_OBJECT_PROPERTIES_H
#define LIBUASSET_ADVANCED_PROPERTY_OBJECT_PROPERTIES_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Frame of the reflected properties of one export. All offsets are relative
 * to that export's payload. Bytes before stream.offset and at or after
 * native_tail_offset are outside this API's semantic scope. */
typedef struct uasset_object_property_frame {
    uint32_t struct_size;
    /** The exact root stream, including its None terminator. Pass this range
     * to the bounded typed property APIs together with the list ordinal. */
    uasset_tagged_stream_range stream;
    /** Ordinary UObject: first byte after its lazy GUID annotation. Class
     * default object: first byte after the tagged stream. May equal size. */
    uint64_t native_tail_offset;
    /** GUID words in native byte order, all zero unless has_lazy_guid is set. */
    uint32_t lazy_guid_words[4];
    uint8_t is_class_default_object;
    uint8_t has_lazy_guid_marker;
    uint8_t has_lazy_guid;
    uint8_t reserved[5];
} uasset_object_property_frame;

/** Enumerate top-level reflected property tags using only a package and
 * export index. UE5 object version >= 1010 requires a nonempty authoritative
 * script range and known UObject framing. For versions 1000..1009 only an
 * ordinary exact native CoreUObject.Object can use its complete base layout
 * without offsets. Its tagged script starts at byte zero and its lazy GUID
 * annotation must end exactly at the end of the export. Other absent ranges,
 * unknown class framing and exact UClass exports are unsupported.
 * Arbitrary native bytes are never scanned. A genuine
 * None-only stream succeeds with an empty list. This does not fill in
 * omitted defaults or decode unknown values or native fields.
 *
 * Both outputs are required and remain unchanged on error. On success
 * release the snapshot with uasset_tagged_property_list_release. Rediscover
 * after editing the export layout. error may be NULL. */
UASSET_API uasset_status uasset_package_read_export_properties(
    uasset_package* package, uint32_t export_index, uasset_object_property_frame* out_frame,
    uasset_tagged_property_list** out_list, uasset_error* error);

/** Verified prefix of an exact UClass export. This is not a property-list
 * result. The lazy GUID bool32 marker is always at payload offset zero.
 * Native bytes at or after native_tail_offset are not inspected. */
typedef struct uasset_uclass_native_prefix {
    uint32_t struct_size;
    uint32_t lazy_guid_words[4];
    uint8_t has_lazy_guid;
    uint8_t reserved[3];
    uint64_t native_tail_offset;
} uasset_uclass_native_prefix;

/** Read only the base UObject annotation of an exact UClass export in a
 * supported uncooked UE5 package. The ClassIndex zero sentinel or an
 * independently verified native CoreUObject.Class import identifies the
 * class. Exact UClass must have no recorded script block; derived classes,
 * CDO bodies and unproven imports are not accepted. Does not decode or
 * validate the remaining UField, UStruct or UClass bytes. out_prefix
 * remains unchanged on error. */
UASSET_API uasset_status uasset_package_get_uclass_native_prefix(
    uasset_package* package, uint32_t export_index, uasset_uclass_native_prefix* out_prefix,
    uasset_error* error);

/* Ordinal top-level property accessors retained from the simple API. Ordinals
 * follow raw wire-order tag positions and are not semantic names. */
/** Counts top-level tagged properties of an export; out_count is unchanged on error. */
UASSET_API uasset_status uasset_package_property_count(uasset_package* package,
                                                       uint32_t export_index, uint32_t* out_count,
                                                       uasset_error* error);
/** Copies one property's resolved name; ordinal zero is the first property. */
UASSET_API uasset_status uasset_package_get_property_name(uasset_package* package,
                                                          uint32_t export_index, uint32_t ordinal,
                                                          uasset_string* out_name,
                                                          uasset_error* error);
/** Reads one plain inline BoolProperty as 0 or 1; ordinal zero is first. */
UASSET_API uasset_status uasset_package_get_property_bool(uasset_package* package,
                                                          uint32_t export_index, uint32_t ordinal,
                                                          uint8_t* out_value, uasset_error* error);
/** Edits one plain inline BoolProperty in place; value must be 0 or 1. */
UASSET_API uasset_status uasset_package_set_property_bool(uasset_package* package,
                                                          uint32_t export_index, uint32_t ordinal,
                                                          uint8_t value, uasset_error* error);
/** Reads one exact plain IntProperty as a 32-bit signed integer. */
UASSET_API uasset_status uasset_package_get_property_int32(uasset_package* package,
                                                           uint32_t export_index, uint32_t ordinal,
                                                           int32_t* out_value, uasset_error* error);
/** Edits one exact plain IntProperty in place without moving offsets or bytes. */
UASSET_API uasset_status uasset_package_set_property_int32(uasset_package* package,
                                                           uint32_t export_index, uint32_t ordinal,
                                                           int32_t value, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif
