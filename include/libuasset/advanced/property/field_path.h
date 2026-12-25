#ifndef LIBUASSET_ADVANCED_PROPERTY_FIELD_PATH_H
#define LIBUASSET_ADVANCED_PROPERTY_FIELD_PATH_H

#include <libuasset/advanced/property/tagged.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Field path view flags. */
enum {
    /** The owner package index was serialized (FMB >= 33 or Release >= 30). */
    LU_FIELD_PATH_FLAG_OWNER_SERIALIZED = 1U << 0,
    /** A single None path or null owner was normalized to an empty path. */
    LU_FIELD_PATH_FLAG_NORMALIZED_EMPTY = 1U << 1
};

/** Opaque decoded FFieldPath value. Release with lu_field_path_release. */
typedef struct lu_field_path_value lu_field_path_value;

/**
 * Borrowed view of one decoded FieldPathProperty value.
 *
 * segments points to segment_count validated FName references in serialized
 * innermost-first order. path is the resolved NUL-terminated display path:
 * the owner object path when an owner was serialized, otherwise the segment
 * names joined by '.'. path is empty after normalization/for an empty path.
 * All pointers remain valid until the value is released.
 */
typedef struct lu_field_path_view {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** LU_FIELD_PATH_FLAG_* bit mask. */
    uint32_t flags;
    /** Serialized owner package index, or 0 when absent/null. */
    int32_t owner_package_index;
    /** Owner classification, or LU_REFERENCE_NULL when no owner. */
    lu_reference_kind owner_reference_kind;
    /** Owner zero-based table index, or -1 when absent/null. */
    int32_t owner_table_index;
    /** Number of path segments. */
    uint32_t segment_count;
    /** Borrowed segment FName references; NULL when segment_count is 0. */
    const lu_name_ref* segments;
    /** Borrowed resolved path bytes. */
    const char* path;
    /** Resolved path byte length excluding the trailing NUL. */
    size_t path_length;
} lu_field_path_view;

/**
 * Read one plain FieldPathProperty by ordinal from a caller-verified tagged
 * stream. Modern and legacy tag generations are accepted. The owner gate
 * uses the stored FortniteMain (>= 33) or Release (>= 30) custom version.
 * Negative path counts, out-of-range names or owners, malformed framing and
 * trailing bytes are rejected. A null owner or single None segment yields an
 * empty path. On success release the value with lu_field_path_release; out is
 * unchanged on error. error may be NULL.
 */
LU_API lu_status lu_package_get_field_path_property(lu_package* package,
                                                    const lu_tagged_stream_range* range,
                                                    uint32_t ordinal, lu_field_path_value** out,
                                                    lu_error* error);

/** Borrow the decoded fields of a FieldPath value. */
LU_API lu_status lu_field_path_get_view(const lu_field_path_value* value, lu_field_path_view* out,
                                        lu_error* error);

/** Release a decoded FieldPath value. NULL is accepted. */
LU_API void lu_field_path_release(lu_field_path_value* value);

/**
 * Decoded FFieldPath component description for standalone encoding.
 *
 * segments holds segment_count existing package FName references in
 * innermost-first order. owner_package_index is written as the owner field
 * when the package's stored versions meet the FMB >= 33 or Release >= 30
 * owner gate; it must be null or an existing package index. A null owner
 * requires segment_count 0 and encodes an empty path with a null owner per
 * the save-side normalization rule; nonzero segments without an owner are
 * rejected rather than discarded. A nonzero owner without the stored gate is
 * unsupported. Outputs are allocated with malloc-compatible storage; release
 * out_data with lu_buffer_release. On error both outputs remain unchanged.
 * error may be NULL.
 */
typedef struct lu_field_path_spec {
    /** Size of this structure in bytes, 0 or sizeof(lu_field_path_spec). */
    uint32_t struct_size;
    /** Stored owner package index; 0 when no owner applies. */
    int32_t owner_package_index;
    /** Number of path segments, innermost field first. */
    uint32_t segment_count;
    /** Contiguous segment FName references; may be NULL when segment_count is 0. */
    const lu_name_ref* segments;
} lu_field_path_spec;

/** Encode one FieldPathProperty value using the package versions and names. */
LU_API lu_status lu_package_encode_field_path_value(const lu_package* package,
                                                    const lu_field_path_spec* value,
                                                    uint8_t** out_data, size_t* out_size,
                                                    lu_error* error);

/** Report whether the stored package versions serialize the FieldPath owner. */
LU_API lu_status lu_package_field_path_owner_serialized(const lu_package* package,
                                                        uint8_t* out_serialized, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
