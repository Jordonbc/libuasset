// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_ASSETS_DATA_ASSET_H
#define LIBUASSET_ADVANCED_ASSETS_DATA_ASSET_H

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned immutable snapshot of a documented UDataAsset/UPrimaryDataAsset export.
 *
 * The snapshot owns copied class-identity strings, the export property frame,
 * tag metadata, exact raw property value bytes and resolved property names.
 * The source package must remain alive while uasset_data_asset_decode_property_value
 * is used, because generic tagged value decoding resolves names and versions
 * through that package.
 */
typedef struct uasset_data_asset uasset_data_asset;

/**
 * Summary of a decoded UDataAsset/UPrimaryDataAsset export.
 */
typedef struct uasset_data_asset_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_asset_family value (DATA_ASSET or PRIMARY_DATA_ASSET). */
    uint32_t family;
    /** Export table index. */
    uint32_t export_index;
    /** Number of top-level reflected property tags. */
    uint32_t property_count;
    /** Serialized export class package index. */
    int32_t class_index;
    /** Serialized export outer package index. */
    int32_t outer_index;
    /** Stored export object-name FName reference. */
    uasset_name_ref object_name;
    /** Nonzero when a tagged AssetBundleData property was found. */
    uint8_t has_asset_bundle_data;
    /** Nonzero when AssetBundleData is exposed as opaque tagged value bytes. */
    uint8_t asset_bundle_data_opaque;
    /** Nonzero when native bytes follow the decoded property frame. */
    uint8_t has_native_payload;
    /** Nonzero when the export is a class default object. */
    uint8_t is_class_default_object;
    /** Nonzero when the lazy-object GUID marker was present. */
    uint8_t has_lazy_guid_marker;
    /** Nonzero when the lazy-object GUID marker carried a GUID. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Lazy-object GUID words in native byte order. */
    uint32_t lazy_guid_words[4];
    /** Complete export payload byte length. */
    uint64_t payload_size;
    /** Reflected tagged stream offset relative to the export payload. */
    uint64_t tagged_stream_offset;
    /** Reflected tagged stream byte length including its None terminator. */
    uint64_t tagged_stream_length;
    /** Export-payload offset after the property frame/lazy annotation. */
    uint64_t native_tail_offset;
    /** Native bytes after the property frame, exposed opaque when present. */
    uint64_t native_tail_size;
    /** Ordinal of the first AssetBundleData tag when present. */
    uint32_t asset_bundle_data_ordinal;
    /** Reserved padding; zero. */
    uint32_t reserved2;
} uasset_data_asset_info;

/**
 * Decodes one package export whose resolved class is UDataAsset or
 * UPrimaryDataAsset.
 *
 * The documented composition has no custom native payload: class identity plus
 * the ordinary reflected tagged property stream. Tagged properties are exposed
 * by metadata, exact value byte spans and generic decoded value snapshots.
 * AssetBundleData has no specified layout here and remains opaque raw bytes.
 * On success *out owns a snapshot released with uasset_data_asset_release; outputs
 * are unchanged on failure.
 */
UASSET_API uasset_status uasset_package_decode_data_asset(const uasset_package* package,
                                                          uint32_t export_index,
                                                          uasset_data_asset** out,
                                                          uasset_error* error);

/** Releases a DataAsset snapshot. NULL is accepted. */
UASSET_API void uasset_data_asset_release(uasset_data_asset* asset);

/** Copies the decoded DataAsset summary. */
UASSET_API uasset_status uasset_data_asset_get_info(const uasset_data_asset* asset,
                                                    uasset_data_asset_info* out,
                                                    uasset_error* error);

/** Copies the resolved export class path as an owned string. */
UASSET_API uasset_status uasset_data_asset_get_class_path(const uasset_data_asset* asset,
                                                          uasset_string* out, uasset_error* error);

/** Copies the resolved export object name as an owned string. */
UASSET_API uasset_status uasset_data_asset_get_object_name(const uasset_data_asset* asset,
                                                           uasset_string* out, uasset_error* error);

/** Copies the resolved export object path as an owned string. */
UASSET_API uasset_status uasset_data_asset_get_object_path(const uasset_data_asset* asset,
                                                           uasset_string* out, uasset_error* error);

/** Copies the validated reflected property frame. */
UASSET_API uasset_status uasset_data_asset_get_property_frame(const uasset_data_asset* asset,
                                                              uasset_object_property_frame* out,
                                                              uasset_error* error);

/** Returns the number of top-level reflected property tags, or 0 for NULL. */
UASSET_API uint32_t uasset_data_asset_property_count(const uasset_data_asset* asset);

/**
 * Copies top-level tag metadata for one ordinal.
 *
 * Offsets are relative to the export payload, matching uasset_tagged_property_info.
 */
UASSET_API uasset_status uasset_data_asset_get_property_info(const uasset_data_asset* asset,
                                                             uint32_t ordinal,
                                                             uasset_tagged_property_info* out,
                                                             uasset_error* error);

/** Copies the resolved property name text for one tag ordinal. */
UASSET_API uasset_status uasset_data_asset_get_property_name(const uasset_data_asset* asset,
                                                             uint32_t ordinal, uasset_string* out,
                                                             uasset_error* error);

/**
 * Finds the first top-level tag by resolved property name.
 *
 * Missing properties set *out_present to 0 and leave other outputs unchanged.
 * Duplicate tags are found in wire order; no defaults are fabricated.
 */
UASSET_API uasset_status uasset_data_asset_find_property(
    const uasset_data_asset* asset, const char* name_utf8, uint8_t* out_present,
    uint32_t* out_ordinal, uasset_tagged_property_info* out_info, uasset_error* error);

/**
 * Borrows exact raw serialized value bytes for one tag ordinal until release.
 *
 * Tags without a serialized value region (for example skipped tags or
 * BoolProperty tagged booleans) return a NULL pointer and zero length. Outputs
 * are unchanged on failure.
 */
UASSET_API uasset_status uasset_data_asset_get_property_value_bytes(const uasset_data_asset* asset,
                                                                    uint32_t ordinal,
                                                                    const uint8_t** out_data,
                                                                    size_t* out_size,
                                                                    uasset_error* error);

/**
 * Decodes one tag value through the generic owned property-value snapshot path.
 *
 * The source package must still be alive. Unsupported/unknown asset-specific
 * layouts such as AssetBundleData are preserved as bounded opaque raw bytes in
 * the value snapshot or rejected by the generic decoder; no layout is guessed.
 */
UASSET_API uasset_status uasset_data_asset_decode_property_value(const uasset_data_asset* asset,
                                                                 uint32_t ordinal,
                                                                 uasset_property_value** out_value,
                                                                 uasset_error* error);

/**
 * Exposes the first tagged AssetBundleData property as opaque value bytes.
 *
 * When absent, *out_present is 0 and other outputs are unchanged. When present,
 * metadata and exact raw value bytes are returned without schema interpretation.
 * Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_data_asset_get_asset_bundle_data(
    const uasset_data_asset* asset, uint8_t* out_present, uint32_t* out_ordinal,
    uasset_tagged_property_info* out_info, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Description of one UDataAsset/UPrimaryDataAsset export payload to encode.
 *
 * The documented composition has no custom native payload: the reflected
 * tagged property stream is the complete asset body, followed by the ordinary
 * lazy-object GUID marker unless the export is a class default object.
 * stream may be NULL for an empty tagged stream; its class_stream field is
 * always forced to the top-level UObject script framing used by the stored
 * package versions. AssetBundleData is an ordinary tagged property and is
 * carried in stream entries without separate native framing.
 */
typedef struct uasset_data_asset_payload_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_data_asset_payload_desc). */
    uint32_t struct_size;
    /** Reflected tagged property stream description; NULL means an empty stream. */
    const uasset_property_stream_desc* stream;
    /** Nonzero when the export is a class default object (no lazy marker). */
    uint8_t is_class_default_object;
    /** Nonzero when the lazy-object marker carries a nonzero GUID. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Lazy GUID words in native host order; all zero when has_lazy_guid is zero. */
    uint32_t lazy_guid_words[4];
} uasset_data_asset_payload_desc;

/**
 * Encodes one UDataAsset/UPrimaryDataAsset export payload.
 *
 * Writes the caller-supplied reflected tagged property stream using stored
 * package versions and byte order, then the lazy-object GUID marker for a
 * non-CDO export. No native prefix or class-specific trailing bytes are
 * invented: DataAsset/UPrimaryDataAsset have no documented native payload.
 * Cooked, filtered, unversioned or unsupported package states are refused;
 * invalid flags, zero GUID words with has_lazy_guid set, and conflicting lazy
 * fields fail closed. On success release out_data with uasset_buffer_release;
 * on error both outputs remain unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_data_asset_payload(
    const uasset_package* package, const uasset_data_asset_payload_desc* desc, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_DATA_ASSET_H */
