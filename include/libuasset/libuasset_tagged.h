#ifndef LIBUASSET_TAGGED_PROPERTIES_H
#define LIBUASSET_TAGGED_PROPERTIES_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/** A caller-identified tagged stream in one export. The library never scans
 * native/opaque data for potential tags. Offset is relative to the export
 * payload; length includes exactly the tagged stream and its None terminator.
 * Set class_stream to 1 only for a root class stream, otherwise 0. Use the
 * export's script serialization offsets when they bound the tagged stream. */
typedef struct lu_tagged_stream_range {
    uint64_t offset;
    uint64_t length;
    uint32_t export_index;
    uint8_t class_stream;
} lu_tagged_stream_range;

/** Immutable snapshot of top-level tag metadata, not property values. */
typedef struct lu_tagged_property_list lu_tagged_property_list;

/** Snapshot for one top-level tag. All offsets are relative to the export
 * payload, not the package or the start of the tagged stream. The name and
 * root type refer to the source package's name table. Match both components
 * of name, and distinguish array elements using array_index. Duplicate tags
 * are retained as separate ordinals; there is no implicit first-match rule. */
typedef struct lu_tagged_property_info {
    uint32_t struct_size;
    lu_name_ref name;
    lu_name_ref root_type;
    uint64_t tag_offset;
    uint64_t tag_size;
    /** When has_value_bytes is zero, both value_offset and value_size are zero. */
    uint64_t value_offset;
    uint64_t value_size;
    /** Size field as stored in the tag, even when serialization was skipped. */
    int32_t declared_size;
    /** Index is zero when has_array_index is zero. */
    int32_t array_index;
    uint8_t has_array_index;
    uint8_t has_value_bytes;
    uint8_t modern;
    /** Uninterpreted modern tag flags byte; zero for legacy tags. */
    uint8_t flags;
    uint8_t skipped_serialize;
    uint8_t binary_or_native_serialize;
    uint8_t has_unknown_flags;
    /** True flag/inline byte. Does not indicate a BoolProperty on its own. */
    uint8_t bool_true;
} lu_tagged_property_info;

/** Parse the entire caller-supplied stream and enumerate non-terminating tags
 * in wire order. Known-framed unsupported types are listed as metadata, not
 * decoded. Invalid ranges, truncated tags, and layouts with indeterminate
 * framing fail without returning a partial list. On error, out_list is
 * unchanged. On success, release the returned list with
 * lu_tagged_property_list_release. The list owns its metadata and can outlive
 * the package, but its name references require the original name table.
 * Rediscover after changing the export layout before using saved ordinals or
 * offsets. error may be NULL. */
LU_API lu_status lu_package_read_tagged_properties(lu_package* package,
                                                   const lu_tagged_stream_range* range,
                                                   lu_tagged_property_list** out_list,
                                                   lu_error* error);

/** Number of recorded tags, excluding None. Returns zero for NULL. */
LU_API uint32_t lu_tagged_property_list_count(const lu_tagged_property_list* list);

/** Fetch metadata by zero-based ordinal; the ordinal is also accepted by
 * numeric property access on the original stream. Out remains unchanged on
 * error. error may be NULL. To resolve names use lu_package_resolve_name;
 * payload slices are available via lu_package_get_export_payload. */
LU_API lu_status lu_tagged_property_list_get(const lu_tagged_property_list* list, uint32_t ordinal,
                                             lu_tagged_property_info* out, lu_error* error);

/** Release a list created by the library. NULL is accepted. */
LU_API void lu_tagged_property_list_release(lu_tagged_property_list* list);

/**
 * Number of non-fatal semantic diagnostics recorded for a property list, such
 * as duplicate property identities (same Name FName and effective ArrayIndex),
 * duplicate stored PropertyGuid values, or unknown tag flag bits. Zero for NULL.
 */
LU_API uint32_t lu_tagged_property_list_diagnostic_count(
    const lu_tagged_property_list* list);

/**
 * Copy one property-list diagnostic, mirroring the package diagnostic
 * accessor. The output message is released with lu_string_release on success.
 * out_severity and out_message are required; out is unchanged on error.
 * error may be NULL.
 */
LU_API lu_status lu_tagged_property_list_get_diagnostic(
    const lu_tagged_property_list* list, uint32_t index, lu_severity* out_severity,
    lu_string* out_message, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
