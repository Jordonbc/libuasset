#ifndef LIBUASSET_CUSTOM_VERSIONS_H
#define LIBUASSET_CUSTOM_VERSIONS_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Unreal FGuid words in A, B, C, D order. Use integer values, not host GUID byte layouts. */
typedef struct lu_custom_version_key {
    uint32_t a, b, c, d;
} lu_custom_version_key;

/**
 * Look up a custom version in a loaded or newly created package. On success, a
 * missing key sets both outputs to zero; a stored version of zero sets found to
 * one. No allocation or string conversion is necessary. All pointers other
 * than error must be non-NULL.
 */
LU_API lu_status lu_package_find_custom_version(const lu_package* package, lu_custom_version_key key,
                                                uint8_t* out_found, int32_t* out_version,
                                                lu_error* error);

/**
 * Evaluates a read-side custom-version gate for one stored key.
 *
 * A missing key is an inactive gate and reports 0 through out_at_least; a
 * stored revision reports 1 when version >= threshold. This mirrors the
 * read-side gate rule used by internal format decoders and does not alter the
 * package. out_at_least remains unchanged on failure; error may be NULL.
 */
LU_API lu_status lu_package_custom_version_at_least(const lu_package* package,
                                                    lu_custom_version_key key,
                                                    int32_t threshold, uint8_t* out_at_least,
                                                    lu_error* error);

/**
 * Declare a GUID/version in a package created by lu_package_create, before
 * adding the first export. A repeated identical declaration is idempotent;
 * conflicting declarations are rejected without changing the previous value.
 * Loaded packages cannot be edited this way, since their opaque payloads may
 * depend on the stored versions. Known ranges are checked as on load. Unknown
 * plugin GUIDs and their signed values are preserved and diagnosed on load.
 * Modern package headers do not store friendly names. The caller is responsible
 * for declaring the versions used when producing its opaque export bytes.
 */
LU_API lu_status lu_package_declare_custom_version(lu_package* package, lu_custom_version_key key,
                                                   int32_t version, lu_error* error);

/**
 * Registers a caller-defined custom version descriptor for subsequent load and
 * validation checks. Registration is process-global and thread-safe.
 *
 * A repeated identical registration is idempotent. A conflicting descriptor for
 * an already-registered key (including built-in keys) is rejected with
 * LU_ERROR_INVALID_ARGUMENT without changing the existing entry. When
 * has_latest_supported is nonzero, negative stored values are malformed and
 * values above latest_supported are unsupported; otherwise the revision is
 * unbounded (preserved signed int32). The name must be non-empty and is copied.
 * This does not alter any already-open package.
 */
LU_API lu_status lu_custom_version_register(lu_custom_version_key key, const char* name,
                                            int32_t latest_supported,
                                            uint8_t has_latest_supported, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
