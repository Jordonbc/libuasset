#ifndef LIBUASSET_ADVANCED_PROPERTY_SOFT_PATH_H
#define LIBUASSET_ADVANCED_PROPERTY_SOFT_PATH_H

#include <libuasset/advanced/property/tagged.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Direct soft-object-path wire encoding selected by stored versions. */
typedef enum lu_soft_path_encoding {
    /** Modern two FName references plus UTF-8 subpath (UE5 >= 1007). */
    LU_SOFT_PATH_ENCODING_MODERN = 1,
    /** Legacy FName asset path plus FString subpath (UE4 >= 514, UE5 < 1007). */
    LU_SOFT_PATH_ENCODING_LEGACY_FNAME_FSTRING = 2,
    /** Legacy single FString full object path (UE4 < 514). */
    LU_SOFT_PATH_ENCODING_LEGACY_FSTRING_ONLY = 3
} lu_soft_path_encoding;

/** Flags describing historical compatibility handling. */
enum {
    /** Modern path used the pre-Utf8SubPaths compatibility subpath branch. */
    LU_SOFT_PATH_FLAG_HISTORICAL_SUBPATH = 1U << 0,
    /** The historical encoded subpath wire is preserved (not exposed). */
    LU_SOFT_PATH_FLAG_RAW_SUBPATH_WIRE = 1U << 1,
    /** Trailing NULs were allowed/trimmed by the pre-193 compatibility rule. */
    LU_SOFT_PATH_FLAG_TRAILING_NUL_COMPAT = 1U << 2
};

/**
 * Decoded FSoftObjectPath value in any documented historical encoding.
 *
 * Either table_index is >= 0 (resolved from the package's soft object path
 * table) or it is -1 (decoded inline). encoding reports the stored table
 * entry or inline form. Names refer to the source package's name table.
 * sub_path is the UTF-8 logical subpath for modern/legacy FName forms;
 * full_path is the UTF-8 legacy single-FString path; rendered_path is the
 * display path. All lu_string fields are owned and must be released with
 * lu_soft_path_decoded_release.
 */
typedef struct lu_soft_path_decoded {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** One of lu_soft_path_encoding. */
    uint32_t encoding;
    /** LU_SOFT_PATH_FLAG_* bit mask. */
    uint32_t flags;
    /** Table index or -1 for inline storage. */
    int32_t table_index;
    /** Modern package-name FName reference. */
    lu_name_ref package_name;
    /** Modern asset-name FName reference. */
    lu_name_ref asset_name;
    /** Legacy FName+FString asset-path FName reference. */
    lu_name_ref legacy_asset_path;
    /** Logical UTF-8 subpath (modern and legacy FName forms). */
    lu_string sub_path;
    /** Legacy raw modern subpath wire bytes, including length prefix/terminator. */
    lu_string raw_sub_path_wire;
    /** Legacy single-FString full path. */
    lu_string full_path;
    /** Rendered display path (package.asset:subpath or legacy string). */
    lu_string rendered_path;
} lu_soft_path_decoded;

/** Release owned strings inside a decoded soft path. NULL is accepted. */
LU_API void lu_soft_path_decoded_release(lu_soft_path_decoded* value);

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
 * lu_soft_path_decoded_release. error may be NULL.
 */
LU_API lu_status lu_package_decode_soft_path_compat(lu_package* package, const uint8_t* data,
                                                    size_t size, lu_soft_path_decoded* out,
                                                    lu_error* error);

/**
 * Read one SoftObjectProperty, SoftClassProperty or historical alias value
 * by ordinal from a caller-verified tagged stream. Modern and legacy tag
 * generations are accepted; the value itself may be a table index or an
 * inline direct path in any documented historical encoding.
 * On error out is unchanged. error may be NULL.
 */
LU_API lu_status lu_package_get_soft_path_property_compat(lu_package* package,
                                                          const lu_tagged_stream_range* range,
                                                          uint32_t ordinal,
                                                          lu_soft_path_decoded* out,
                                                          lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
