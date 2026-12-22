#ifndef LIBUASSET_SOFT_PATH_PROPERTY_H
#define LIBUASSET_SOFT_PATH_PROPERTY_H

#include "libuasset_tagged.h"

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
 * When the package's validated soft path list is nonempty (UE5 >= 1008),
 * the input must be exactly one in-range int32 index. Otherwise it must
 * be exactly one inline path. No fallback between the two encodings.
 * On error out is unchanged. This does not edit any package bytes.
 * error may be NULL. */
LU_API lu_status lu_package_decode_soft_path_value(lu_package* package, const uint8_t* data,
                                                   size_t size, lu_soft_path_value* out,
                                                   lu_error* error);

/** Resolve a modern SoftObjectProperty (including the soft class use of
 * that tag) or a stock native CoreUObject SoftObjectPath StructProperty by
 * ordinal in an exact caller-supplied tagged stream. The range returned by
 * lu_package_read_export_properties may be used. Requires UE5 complete-type
 * tags and the exact native-value rules above. Unknown identities, omitted
 * values and unverified framing are not interpreted. On failure out remains
 * unchanged; no mutation is possible. error may be NULL. */
LU_API lu_status lu_package_get_soft_path_property(lu_package* package,
                                                   const lu_tagged_stream_range* range,
                                                   uint32_t ordinal, lu_soft_path_value* out,
                                                   lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
