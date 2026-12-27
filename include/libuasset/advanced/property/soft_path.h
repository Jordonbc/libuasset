// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_SOFT_PATH_H
#define LIBUASSET_ADVANCED_PROPERTY_SOFT_PATH_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Direct soft-object-path wire encoding selected by stored versions. */
typedef enum uasset_soft_path_encoding {
    /** Modern two FName references plus UTF-8 subpath (UE5 >= 1007). */
    UASSET_SOFT_PATH_ENCODING_MODERN = 1,
    /** Legacy FName asset path plus FString subpath (UE4 >= 514, UE5 < 1007). */
    UASSET_SOFT_PATH_ENCODING_LEGACY_FNAME_FSTRING = 2,
    /** Legacy single FString full object path (UE4 < 514). */
    UASSET_SOFT_PATH_ENCODING_LEGACY_FSTRING_ONLY = 3
} uasset_soft_path_encoding;

/** Flags describing historical compatibility handling. */
enum {
    /** Modern path used the pre-Utf8SubPaths compatibility subpath branch. */
    UASSET_SOFT_PATH_FLAG_HISTORICAL_SUBPATH = 1U << 0,
    /** The historical encoded subpath wire is preserved (not exposed). */
    UASSET_SOFT_PATH_FLAG_RAW_SUBPATH_WIRE = 1U << 1,
    /** Trailing NULs were allowed/trimmed by the pre-193 compatibility rule. */
    UASSET_SOFT_PATH_FLAG_TRAILING_NUL_COMPAT = 1U << 2
};

/**
 * Decoded FSoftObjectPath value in any documented historical encoding.
 *
 * Either table_index is >= 0 (resolved from the package's soft object path
 * table) or it is -1 (decoded inline). encoding reports the stored table
 * entry or inline form. Names refer to the source package's name table.
 * sub_path is the UTF-8 logical subpath for modern/legacy FName forms;
 * full_path is the UTF-8 legacy single-FString path; rendered_path is the
 * display path. All uasset_string fields are owned and must be released with
 * uasset_soft_path_decoded_release.
 */
typedef struct uasset_soft_path_decoded {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** One of uasset_soft_path_encoding. */
    uint32_t encoding;
    /** UASSET_SOFT_PATH_FLAG_* bit mask. */
    uint32_t flags;
    /** Table index or -1 for inline storage. */
    int32_t table_index;
    /** Modern package-name FName reference. */
    uasset_name_ref package_name;
    /** Modern asset-name FName reference. */
    uasset_name_ref asset_name;
    /** Legacy FName+FString asset-path FName reference. */
    uasset_name_ref legacy_asset_path;
    /** Logical UTF-8 subpath (modern and legacy FName forms). */
    uasset_string sub_path;
    /** Legacy raw modern subpath wire bytes, including length prefix/terminator. */
    uasset_string raw_sub_path_wire;
    /** Legacy single-FString full path. */
    uasset_string full_path;
    /** Rendered display path (package.asset:subpath or legacy string). */
    uasset_string rendered_path;
} uasset_soft_path_decoded;

/** Release owned strings inside a decoded soft path. NULL is accepted. */
UASSET_API void uasset_soft_path_decoded_release(uasset_soft_path_decoded* value);

/**
 * Decode one bounded archive FSoftObjectPath value using the package's
 * stored versions to select the modern or legacy encoding.
 *
 * When the package's soft object path table is nonempty (summary count > 0),
 * the input must be exactly one valid four-byte table index; otherwise it must
 * be exactly one inline direct path in the selected encoding. Modern
 * pre-192 compatibility subpaths and pre-193 trailing-NUL trimming use the
 * shared validated reader; no unverified fallback encoding is guessed.
 * On error out is unchanged. Release a successful result with
 * uasset_soft_path_decoded_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_soft_path_compat(uasset_package* package,
                                                                const uint8_t* data, size_t size,
                                                                uasset_soft_path_decoded* out,
                                                                uasset_error* error);

/**
 * Read one SoftObjectProperty, SoftClassProperty or historical alias value
 * by ordinal from a caller-verified tagged stream. Modern and legacy tag
 * generations are accepted; the value itself may be a table index or an
 * inline direct path in any documented historical encoding.
 * On error out is unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_get_soft_path_property_compat(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    uasset_soft_path_decoded* out, uasset_error* error);

/** An exact modern soft path resolved from an export value, not a lookup
 * by a caller-supplied table index. table_index is -1 for inline storage.
 * The two FNames refer to the source package's name table. sub_path owns
 * its UTF-8 bytes; use length even if content includes NUL bytes, and
 * release it with uasset_string_release before overwriting or discarding it. */
typedef struct uasset_soft_path_value {
    int32_t table_index;
    uasset_name_ref package_name;
    uasset_name_ref asset_name;
    uasset_string sub_path;
} uasset_soft_path_value;

/** Decode a caller-bounded archive FSoftObjectPath value. Requires the
 * modern two-FName layout (UE5 >= 1007) and FortniteMain custom version
 * >= 193, so historical string fallback and NUL trimming are not guessed.
 * When the package's validated soft path list is nonempty (summary count > 0),
 * the input must be exactly one in-range int32 index. Otherwise it must
 * be exactly one inline path. No fallback between the two encodings.
 * On error out is unchanged. This does not edit any package bytes.
 * error may be NULL. */
UASSET_API uasset_status uasset_package_decode_soft_path_value(uasset_package* package,
                                                               const uint8_t* data, size_t size,
                                                               uasset_soft_path_value* out,
                                                               uasset_error* error);

/** Resolve a modern SoftObjectProperty (including the soft class use of
 * that tag) or a stock native CoreUObject SoftObjectPath StructProperty by
 * ordinal in an exact caller-supplied tagged stream. Historical soft
 * descriptor tag names SoftClassProperty and AssetObjectProperty are
 * accepted on this read path with the same plain modern value layout; writes
 * remain restricted to the canonical SoftObjectProperty tag. The range
 * returned by uasset_package_read_export_properties may be used. Requires UE5
 * complete-type tags and the exact native-value rules above. Unknown
 * identities, omitted values and unverified framing are not interpreted. On
 * failure out remains unchanged; no mutation is possible. error may be NULL. */
UASSET_API uasset_status uasset_package_get_soft_path_property(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    uasset_soft_path_value* out, uasset_error* error);

/** Replace a four-byte indexed modern SoftObjectProperty with an existing
 * entry from the same nonempty path table, without table mutation. Both
 * paths must target the exact same non-null package FName (index and
 * suffix), and a non-null asset. Caller handles target class compatibility.
 * No package dependency changes, table insertion, lookup or legacy fallback.
 * Wrong storage, invalid indices and all other failures leave bytes unchanged. */
UASSET_API uasset_status uasset_package_set_soft_path_property_index(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    int32_t replacement_index, uasset_error* error);

/** Replace the asset FName and counted UTF-8 subpath of a non-null modern
 * SoftObjectProperty when the archive path table is empty. Keeps the stored
 * package FName intact and only accepts the same encoded byte width.
 * sub_path may be NULL only for length zero. No transcoding, external lookup
 * or legacy fallback. Both paths must have non-null package and asset names.
 * Invalid names, UTF-8, storage, sizes or framing leave bytes unchanged. */
UASSET_API uasset_status uasset_package_set_soft_path_property_inline(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    uasset_name_ref asset_name, const uint8_t* sub_path, size_t sub_path_length,
    uasset_error* error);

/**
 * Clear a modern indexed SoftObjectProperty to an existing null path table
 * entry without table mutation.
 *
 * The property must currently hold a non-null indexed path and the supplied
 * table index must decode to an existing all-None path with an empty subpath.
 * This writes only the existing four-byte index value; dependencies, table
 * entries, tags and all other bytes are unchanged. No table insertion, lookup
 * or legacy encoding is performed. On failure the package is unchanged.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_clear_soft_path_property_to_null(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    int32_t null_table_index, uasset_error* error);

/** Resolve a modern FSoftObjectPath storage value from an explicit component
 * description using the package's byte order, versions, name table and
 * parsed soft path table. When the validated table is nonempty the single
 * four-byte table index is written; when it is empty the inline modern
 * package/asset FNames and counted UTF-8 sub-path are written. Requires UE5
 * 1007+ and FortniteMain 193+ for the inline form. Names must be table-valid
 * and the null path uses all-None names with an empty subpath. sub_path may be NULL only for zero
 * length and must be valid UTF-8. Release out_data with uasset_buffer_release; on
 * error both outputs are unchanged. */
UASSET_API uasset_status uasset_package_encode_soft_path_value(const uasset_package* package,
                                                               const uasset_soft_path_value* path,
                                                               uint8_t** out_data, size_t* out_size,
                                                               uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
