#ifndef LIBUASSET_ADVANCED_PROPERTY_SOFT_PATH_PROPERTY_H
#define LIBUASSET_ADVANCED_PROPERTY_SOFT_PATH_PROPERTY_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** An exact modern soft path resolved from an export value, not a lookup
 * by a caller-supplied table index. table_index is -1 for inline storage.
 * The two FNames refer to the source package's name table. sub_path owns
 * its UTF-8 bytes; use length even if content includes NUL bytes, and
 * release it with lu_string_release before overwriting or discarding it. */
typedef struct lu_soft_path_value {
    int32_t table_index;
    lu_name_ref package_name;
    lu_name_ref asset_name;
    lu_string sub_path;
} lu_soft_path_value;

/** Decode a caller-bounded archive FSoftObjectPath value. Requires the
 * modern two-FName layout (UE5 >= 1007) and FortniteMain custom version
 * >= 193, so historical string fallback and NUL trimming are not guessed.
 * When the package's validated soft path list is nonempty (summary count > 0),
 * the input must be exactly one in-range int32 index. Otherwise it must
 * be exactly one inline path. No fallback between the two encodings.
 * On error out is unchanged. This does not edit any package bytes.
 * error may be NULL. */
LU_API lu_status lu_package_decode_soft_path_value(lu_package* package, const uint8_t* data,
                                                   size_t size, lu_soft_path_value* out,
                                                   lu_error* error);

/** Resolve a modern SoftObjectProperty (including the soft class use of
 * that tag) or a stock native CoreUObject SoftObjectPath StructProperty by
 * ordinal in an exact caller-supplied tagged stream. Historical soft
 * descriptor tag names SoftClassProperty and AssetObjectProperty are
 * accepted on this read path with the same plain modern value layout; writes
 * remain restricted to the canonical SoftObjectProperty tag. The range
 * returned by lu_package_read_export_properties may be used. Requires UE5
 * complete-type tags and the exact native-value rules above. Unknown
 * identities, omitted values and unverified framing are not interpreted. On
 * failure out remains unchanged; no mutation is possible. error may be NULL. */
LU_API lu_status lu_package_get_soft_path_property(lu_package* package,
                                                   const lu_tagged_stream_range* range,
                                                   uint32_t ordinal, lu_soft_path_value* out,
                                                   lu_error* error);

/** Replace a four-byte indexed modern SoftObjectProperty with an existing
 * entry from the same nonempty path table, without table mutation. Both
 * paths must target the exact same non-null package FName (index and
 * suffix), and a non-null asset. Caller handles target class compatibility.
 * No package dependency changes, table insertion, lookup or legacy fallback.
 * Wrong storage, invalid indices and all other failures leave bytes unchanged. */
LU_API lu_status lu_package_set_soft_path_property_index(lu_package* package,
                                                         const lu_tagged_stream_range* range,
                                                         uint32_t ordinal,
                                                         int32_t replacement_index,
                                                         lu_error* error);

/** Replace the asset FName and counted UTF-8 subpath of a non-null modern
 * SoftObjectProperty when the archive path table is empty. Keeps the stored
 * package FName intact and only accepts the same encoded byte width.
 * sub_path may be NULL only for length zero. No transcoding, external lookup
 * or legacy fallback. Both paths must have non-null package and asset names.
 * Invalid names, UTF-8, storage, sizes or framing leave bytes unchanged. */
LU_API lu_status lu_package_set_soft_path_property_inline(lu_package* package,
                                                          const lu_tagged_stream_range* range,
                                                          uint32_t ordinal, lu_name_ref asset_name,
                                                          const uint8_t* sub_path,
                                                          size_t sub_path_length, lu_error* error);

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
LU_API lu_status lu_package_clear_soft_path_property_to_null(lu_package* package,
                                                             const lu_tagged_stream_range* range,
                                                             uint32_t ordinal,
                                                             int32_t null_table_index,
                                                             lu_error* error);

/** Resolve a modern FSoftObjectPath storage value from an explicit component
 * description using the package's byte order, versions, name table and
 * parsed soft path table. When the validated table is nonempty the single
 * four-byte table index is written; when it is empty the inline modern
 * package/asset FNames and counted UTF-8 sub-path are written. Requires UE5
 * 1007+ and FortniteMain 193+ for the inline form. Names must be table-valid
 * and the null path uses all-None names with an empty subpath. sub_path may be NULL only for zero
 * length and must be valid UTF-8. Release out_data with lu_buffer_release; on
 * error both outputs are unchanged. */
LU_API lu_status lu_package_encode_soft_path_value(const lu_package* package,
                                                   const lu_soft_path_value* path,
                                                   uint8_t** out_data, size_t* out_size,
                                                   lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
