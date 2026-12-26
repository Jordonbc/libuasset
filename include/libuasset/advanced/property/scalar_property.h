#ifndef LIBUASSET_ADVANCED_PROPERTY_SCALAR_PROPERTY_H
#define LIBUASSET_ADVANCED_PROPERTY_SCALAR_PROPERTY_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/numeric.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Supported automatically dispatched scalar families. Numeric has its own
 * exact numeric kind; storage widths are never used to infer a family. */
typedef enum uasset_scalar_property_kind {
    UASSET_SCALAR_PROPERTY_NUMERIC = 1,
    UASSET_SCALAR_PROPERTY_BOOL = 2,
    UASSET_SCALAR_PROPERTY_NAME = 3
} uasset_scalar_property_kind;

typedef struct uasset_scalar_property_value {
    uint32_t struct_size;
    uint32_t kind;
    union {
        uasset_numeric_value numeric;
        uint8_t boolean;
        /** The raw name index and number, not a formatted string. */
        uasset_name_ref name;
    } value;
} uasset_scalar_property_value;

/** Immutable captured identity and typed value for one top-level scalar. */
typedef struct uasset_scalar_property_snapshot uasset_scalar_property_snapshot;

typedef struct uasset_scalar_property_info {
    uint32_t struct_size;
    uint32_t export_index;
    uint32_t ordinal;
    uasset_tagged_property_info tag;
    uasset_scalar_property_value value;
} uasset_scalar_property_info;

/** Discover the exact script stream and dispatch an existing tagged scalar by
 * zero-based ordinal. No caller-provided byte range, value type or optional
 * default is used. Unknown, skipped, native or otherwise unsupported tags
 * return UNSUPPORTED_OPERATION. Invalid ordinal, malformed framing/type widths
 * and codec-specific errors are distinguished. On success release the snapshot
 * with uasset_scalar_property_snapshot_release. Out remains unchanged on failure.
 * Use uasset_package_read_export_properties to enumerate all tags first. */
UASSET_API uasset_status uasset_package_read_export_scalar(uasset_package* package, uint32_t export_index,
                                               uint32_t ordinal, uasset_scalar_property_snapshot** out,
                                               uasset_error* error);

/** Copy captured metadata and value bits. The snapshot may outlive the source
 * package, although resolving its raw name references requires the original
 * name table. Out remains unchanged on failure; error may be NULL. */
UASSET_API uasset_status uasset_scalar_property_snapshot_get_info(const uasset_scalar_property_snapshot* snapshot,
                                                      uasset_scalar_property_info* out,
                                                      uasset_error* error);

/** Edit one existing scalar in memory. Start from the snapshot's copied value,
 * change its selected member, and call this before saving the package.
 * The originating package must still be live. If the stored tag, original wire
 * bits or owner no longer match, refuse without editing. Other errors also
 * leave the package unchanged. No type/width conversion, name insertion,
 * reordering or offset changes occur. This does not make the package safe
 * for concurrent use. */
UASSET_API uasset_status uasset_package_set_export_scalar(uasset_package* package,
                                              const uasset_scalar_property_snapshot* snapshot,
                                              const uasset_scalar_property_value* replacement,
                                              uasset_error* error);

/** Release a snapshot created by the library. NULL is accepted. */
UASSET_API void uasset_scalar_property_snapshot_release(uasset_scalar_property_snapshot* snapshot);

#ifdef __cplusplus
}
#endif
#endif
