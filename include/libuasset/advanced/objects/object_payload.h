#ifndef LIBUASSET_ADVANCED_OBJECTS_OBJECT_PAYLOAD_H
#define LIBUASSET_ADVANCED_OBJECTS_OBJECT_PAYLOAD_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned, read-only framing snapshot of one export's object payload.
 *
 * The snapshot partitions the exact export payload into opaque native bytes,
 * the versioned script-property stream, the lazy-object GUID marker and opaque
 * trailing native bytes. It validates only documented framing; it does not
 * interpret class-specific native fields or reconstruct omitted properties.
 */
typedef struct lu_object_payload lu_object_payload;

/** Family of an export object inferred from its class path and flags. */
typedef enum lu_object_payload_family {
    /** Class path could not be resolved to a documented family. */
    LU_OBJECT_PAYLOAD_UNKNOWN = 0,
    /** Exact ordinary CoreUObject.Object. */
    LU_OBJECT_PAYLOAD_OBJECT = 1,
    /** Exact CoreUObject.Class object (class_index 0 or verified import). */
    LU_OBJECT_PAYLOAD_EXACT_UCLASS = 2,
    /** Class-derived object (including Engine.BlueprintGeneratedClass). */
    LU_OBJECT_PAYLOAD_CLASS = 3,
    /** CoreUObject.ScriptStruct schema object. */
    LU_OBJECT_PAYLOAD_STRUCT = 4,
    /** CoreUObject.Function object. */
    LU_OBJECT_PAYLOAD_FUNCTION = 5,
    /** UEnum/UUserDefinedEnum family object (reflected tags only). */
    LU_OBJECT_PAYLOAD_ENUM = 6,
    /** Exact CoreUObject.Field object. */
    LU_OBJECT_PAYLOAD_FIELD = 7
} lu_object_payload_family;

/**
 * Public framing record. All offsets are relative to the export payload start.
 *
 * For an export flagged as a class default object no lazy-object GUID marker
 * is expected: marker_size is zero. An exact UClass export has no script
 * block; its marker begins at byte zero. For other objects the marker follows
 * the script stream. Bytes before script_offset and at or after
 * native_tail_offset remain opaque and are never scanned or interpreted.
 */
typedef struct lu_object_payload_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_object_payload_family. */
    uint32_t family;
    /** Raw stored export object flags, unchanged. */
    uint32_t object_flags;
    /** Reserved, zero. */
    uint32_t reserved0;
    /** Export class package index. */
    int32_t class_ref;
    /** Export super package index. */
    int32_t super_ref;
    /** Export template package index. */
    int32_t template_ref;
    /** Export outer package index. */
    int32_t outer_ref;
    /** Complete export payload byte length. */
    uint64_t payload_size;
    /** Start of opaque native prefix before the script block. */
    uint64_t prefix_offset;
    /** Byte length of the opaque native prefix. */
    uint64_t prefix_size;
    /** Start of the tagged script-property stream. */
    uint64_t script_offset;
    /** Byte length of the tagged script-property stream (including None). */
    uint64_t script_size;
    /** Start of the lazy-object GUID marker (zero when not present). */
    uint64_t marker_offset;
    /** Marker length in bytes: 0, 4 (no GUID) or 20 (with GUID). */
    uint64_t marker_size;
    /** First byte after framing known to this snapshot. */
    uint64_t native_tail_offset;
    /** Uninterpreted payload byte count from native_tail_offset to end. */
    uint64_t native_tail_size;
    /** Lazy GUID words in native byte order; zero unless has_lazy_guid. */
    uint32_t lazy_guid_words[4];
    /** Nonzero when the export carries the class-default-object flag. */
    uint8_t is_class_default_object;
    /** Nonzero when the export entry stores script offset fields. */
    uint8_t has_script_offset_fields;
    /** Nonzero when a validated tagged script stream is present. */
    uint8_t has_script_block;
    /** Nonzero when the lazy marker is present and validated. */
    uint8_t has_lazy_marker;
    /** Nonzero when the marker carries a nonzero FGuid. */
    uint8_t has_lazy_guid;
    /** Nonzero for a root class-control stream (UObject scripts). */
    uint8_t script_has_class_control_gate;
    /** Reserved, zero. */
    uint8_t reserved[2];
} lu_object_payload_info;

/**
 * Decodes the object payload framing of one export.
 *
 * Supports uncooked UE5 packages at FileVersionUE5 >= 1000. For packages that
 * store script offsets (UE5 >= 1010) the stored range is authoritative and
 * must be a nonempty valid stream for ordinary objects or empty for an exact
 * UClass; an exact UClass marker starts at byte zero. Class default objects
 * have no lazy marker. The lazy marker is a strict 32-bit archive boolean
 * (0/1) plus an optional nonzero 16-byte GUID. Any resolved class-family path
 * with authoritative script offsets uses the same UObject base framing
 * (opaque prefix, script stream, marker, opaque tail); classes without offsets
 * remain unsupported except the proven legacy UE5 1000..1009 exact UObject and
 * exact UClass frames. For the legacy exact UObject frame, byte 0 through the
 * None terminator is the complete tagged script stream and must be followed
 * only by the lazy marker; that validated stream is authoritative for object
 * graph reference extraction. Enum class names are classified diagnostically
 * without decoding undocumented native enum fields.
 *
 * Unsupported class/version combinations return LU_ERROR_UNSUPPORTED_OPERATION.
 * Malformed known framing returns LU_ERROR_MALFORMED_PROPERTY. On failure
 * *out_payload is unchanged. On success release with lu_object_payload_release.
 * error may be NULL.
 */
LU_API lu_status lu_package_decode_object_payload(const lu_package* package, uint32_t export_index,
                                                  lu_object_payload** out_payload, lu_error* error);

/** Copies the snapshot's framing record. out is unchanged on error. */
LU_API lu_status lu_object_payload_get_info(const lu_object_payload* payload,
                                            lu_object_payload_info* out_info, lu_error* error);

/**
 * Copies the resolved class path text (UTF-8) for the export.
 *
 * An exact UClass selected by class_index 0 has an empty class path. error may
 * be NULL. The returned string is owned by the library; release it with
 * lu_string_release. out remains unchanged on error.
 */
LU_API lu_status lu_object_payload_get_class_path(const lu_object_payload* payload, lu_string* out,
                                                  lu_error* error);

/**
 * Borrows the opaque native prefix bytes before the tagged script stream.
 *
 * The view is valid until the payload snapshot is released. Empty prefix
 * returns NULL/0. Outputs are unchanged on failure. error may be NULL.
 */
LU_API lu_status lu_object_payload_get_prefix_bytes(const lu_object_payload* payload,
                                                    const uint8_t** out_data, size_t* out_size,
                                                    lu_error* error);

/**
 * Borrows the validated tagged script-property stream bytes.
 *
 * Exact UClass exports have no script block and return NULL/0. The view is
 * valid until the payload snapshot is released. Outputs are unchanged on
 * failure. error may be NULL.
 */
LU_API lu_status lu_object_payload_get_script_bytes(const lu_object_payload* payload,
                                                    const uint8_t** out_data, size_t* out_size,
                                                    lu_error* error);

/**
 * Borrows the validated lazy-object GUID marker bytes.
 *
 * Exports without a marker (for example class default objects) return NULL/0.
 * The view is valid until the payload snapshot is released. Outputs are
 * unchanged on failure. error may be NULL.
 */
LU_API lu_status lu_object_payload_get_marker_bytes(const lu_object_payload* payload,
                                                    const uint8_t** out_data, size_t* out_size,
                                                    lu_error* error);

/**
 * Borrows opaque trailing native bytes after the script/marker frame.
 *
 * The bytes are never interpreted as tags or class-specific fields. Empty
 * tail returns NULL/0. The view is valid until the payload snapshot is
 * released. Outputs are unchanged on failure. error may be NULL.
 */
LU_API lu_status lu_object_payload_get_native_tail_bytes(const lu_object_payload* payload,
                                                         const uint8_t** out_data, size_t* out_size,
                                                         lu_error* error);

/**
 * Borrows the complete exact export payload bytes.
 *
 * The view covers prefix, script, marker and native tail in stored order and
 * is valid until the payload snapshot is released. Outputs are unchanged on
 * failure. error may be NULL.
 */
LU_API lu_status lu_object_payload_get_payload_bytes(const lu_object_payload* payload,
                                                     const uint8_t** out_data, size_t* out_size,
                                                     lu_error* error);

/** One caller-supplied lazy GUID remap entry for read-side classification. */
typedef struct lu_lazy_guid_remap_entry {
    /** Source GUID words in native word order (matching info.lazy_guid_words). */
    uint32_t from_words[4];
    /** Target GUID words; must not be all zero. */
    uint32_t to_words[4];
} lu_lazy_guid_remap_entry;

/**
 * Classifies a validated lazy GUID annotation through a caller-supplied table.
 *
 * Does not mutate the payload or write archive context. The first entry whose
 * from_words equal the stored lazy GUID words is selected; duplicate from_words
 * use first-match order deterministically. When the payload carries no lazy
 * GUID (or the marker has no GUID), out_words receives the stored words (zeros
 * if absent), out_remapped is zero and out_entry_index is UINT32_MAX.
 * Nonzero out_remapped reports a matching remap entry was applied to out_words.
 * Outputs remain unchanged on error. error may be NULL.
 */
LU_API lu_status lu_object_payload_classify_guid_remap(const lu_object_payload* payload,
                                                       const lu_lazy_guid_remap_entry* entries,
                                                       uint32_t entry_count, uint32_t out_words[4],
                                                       uint8_t* out_remapped,
                                                       uint32_t* out_entry_index, lu_error* error);

/** Releases a payload snapshot. NULL is accepted. */
LU_API void lu_object_payload_release(lu_object_payload* payload);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_OBJECTS_OBJECT_PAYLOAD_H */
