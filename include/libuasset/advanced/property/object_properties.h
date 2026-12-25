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
typedef struct lu_object_property_frame {
    uint32_t struct_size;
    /** The exact root stream, including its None terminator. Pass this range
     * to the bounded typed property APIs together with the list ordinal. */
    lu_tagged_stream_range stream;
    /** Ordinary UObject: first byte after its lazy GUID annotation. Class
     * default object: first byte after the tagged stream. May equal size. */
    uint64_t native_tail_offset;
    /** GUID words in native byte order, all zero unless has_lazy_guid is set. */
    uint32_t lazy_guid_words[4];
    uint8_t is_class_default_object;
    uint8_t has_lazy_guid_marker;
    uint8_t has_lazy_guid;
    uint8_t reserved[5];
} lu_object_property_frame;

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
 * release the snapshot with lu_tagged_property_list_release. Rediscover
 * after editing the export layout. error may be NULL. */
LU_API lu_status lu_package_read_export_properties(lu_package* package, uint32_t export_index,
                                                   lu_object_property_frame* out_frame,
                                                   lu_tagged_property_list** out_list,
                                                   lu_error* error);

/** Verified prefix of an exact UClass export. This is not a property-list
 * result. The lazy GUID bool32 marker is always at payload offset zero.
 * Native bytes at or after native_tail_offset are not inspected. */
typedef struct lu_uclass_native_prefix {
    uint32_t struct_size;
    uint32_t lazy_guid_words[4];
    uint8_t has_lazy_guid;
    uint8_t reserved[3];
    uint64_t native_tail_offset;
} lu_uclass_native_prefix;

/** Read only the base UObject annotation of an exact UClass export in a
 * supported uncooked UE5 package. The ClassIndex zero sentinel or an
 * independently verified native CoreUObject.Class import identifies the
 * class. Exact UClass must have no recorded script block; derived classes,
 * CDO bodies and unproven imports are not accepted. Does not decode or
 * validate the remaining UField, UStruct or UClass bytes. out_prefix
 * remains unchanged on error. */
LU_API lu_status lu_package_get_uclass_native_prefix(lu_package* package, uint32_t export_index,
                                                     lu_uclass_native_prefix* out_prefix,
                                                     lu_error* error);

#ifdef __cplusplus
}
#endif

#endif
