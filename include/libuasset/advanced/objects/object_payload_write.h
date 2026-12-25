#ifndef LIBUASSET_ADVANCED_OBJECTS_OBJECT_PAYLOAD_WRITE_H
#define LIBUASSET_ADVANCED_OBJECTS_OBJECT_PAYLOAD_WRITE_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/property_stream_write.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Per-entry filtering rule for reflected property-set emission. */
typedef enum lu_reflected_property_rule_flag {
    /** Omit the property entirely (for example transient/duplicate-transient). */
    LU_REFLECTED_RULE_TRANSIENT = 1U,
    /** Omit the property when its encoded value equals default_value. */
    LU_REFLECTED_RULE_OMIT_IF_EQUAL = 2U,
    /** Emit a zero-value SkippedSerialize tag when equal to default_value. */
    LU_REFLECTED_RULE_SKIP_IF_EQUAL = 4U
} lu_reflected_property_rule_flag;

/** One reflected-property filtering rule aligned with lu_property_stream_desc.entries. */
typedef struct lu_reflected_property_rule {
    /** Zero or one lu_reflected_property_rule_flag value. */
    uint32_t flags;
    /** Caller-encoded exact default value bytes for equality comparison. */
    const uint8_t* default_value;
    /** Byte length of default_value. */
    size_t default_value_size;
} lu_reflected_property_rule;

/**
 * Safe-case UObject/UClass export payload composition request.
 *
 * The payload is assembled in stored order as:
 *   prefix bytes (opaque native fields before Super::Serialize)
 *   + optional tagged script stream encoded with lu_property_stream_desc
 *   + optional lazy-object GUID marker (4-byte bool plus optional 16-byte GUID)
 *   + tail bytes (opaque native fields after the script/marker frame).
 *
 * For an ordinary UObject or UClass export request has_script=1 with a
 * class_stream=1 descriptor (UE5 >= 1011) and include_marker=1. For an exact
 * UClass::StaticClass() export request has_script=0 and include_marker=1 with
 * an empty prefix so the marker starts at payload byte zero. For a CDO body
 * request include_marker=0; no lazy marker is emitted. Class-specific native
 * fields remain opaque prefix/tail bytes.
 */
typedef struct lu_object_payload_compose_desc {
    /** Size of this structure; must equal sizeof(lu_object_payload_compose_desc). */
    uint32_t struct_size;
    /** Script source: 0 none, 1 encode stream descriptor, 2 preencoded_script bytes. */
    uint8_t has_script;
    /** Nonzero to emit the lazy-object GUID marker (ordinary UObject/exact UClass). */
    uint8_t include_marker;
    /** Nonzero when the lazy marker carries a nonzero GUID (requires include_marker). */
    uint8_t has_lazy_guid;
    /** Reserved padding; must be zero. */
    uint8_t reserved;
    /** Lazy GUID words in native host order; all zero when has_lazy_guid is zero. */
    uint32_t lazy_guid_words[4];
    /** Opaque native prefix bytes; may be NULL only when prefix_size is zero. */
    const uint8_t* prefix;
    /** Byte length of prefix. */
    size_t prefix_size;
    /** Tagged script stream descriptor; required when has_script is 1. */
    const lu_property_stream_desc* stream;
    /** Preencoded complete tagged script bytes; required when has_script is 2. */
    const uint8_t* preencoded_script;
    /** Byte length of preencoded_script. */
    size_t preencoded_script_size;
    /** Opaque native tail bytes; may be NULL only when tail_size is zero. */
    const uint8_t* tail;
    /** Byte length of tail. */
    size_t tail_size;
} lu_object_payload_compose_desc;

/**
 * Composes one complete object export payload using the stored package byte
 * order and versions.
 *
 * The script stream is encoded by lu_package_encode_property_stream (the
 * canonical tag/type-tree encoder). Prefix and tail bytes are preserved
 * verbatim and never parsed. The marker uses the package byte order; a
 * has_lazy_guid marker must carry a nonzero GUID. Output is an independent
 * buffer released with lu_buffer_release. On failure both outputs remain
 * unchanged and no package state is modified. error may be NULL.
 *
 * This composer does not interpret class-specific native fields, does not
 * synthesize UStruct/UClass/UFunction schema or bytecode fields, and does not
 * update export table offsets; callers place the result with
 * lu_package_set_export_payload using the composed script range.
 */
LU_API lu_status lu_package_encode_object_payload(const lu_package* package,
                                                  const lu_object_payload_compose_desc* desc,
                                                  uint8_t** out_data, size_t* out_size,
                                                  lu_error* error);

/**
 * Encodes a reflected property stream after applying caller-supplied logical
 * property-set rules in schema order.
 *
 * entries in desc are already in target schema/ordered emission order; this
 * function does not reorder tags. rules may be NULL only when rule_count is
 * zero, in which case all entries pass through unchanged. Otherwise rule_count
 * must equal desc->entry_count. For each aligned entry:
 *   - TRANSIENT drops the entry without validating/emitting it;
 *   - OMIT_IF_EQUAL drops it when value_size equals default_value_size and
 *     the bytes match;
 *   - SKIP_IF_EQUAL emits a zero-value tag with SkippedSerialize set when the
 *     bytes match (existing BoolTrue/native flags are cleared for the skipped
 *     tag);
 *   - otherwise the original entry is emitted unchanged.
 * The emitted stream is encoded by lu_package_encode_property_stream using
 * stored package versions and byte order. Default bytes are compared exactly
 * as encoded; container delta semantics remain caller-owned. Outputs remain
 * unchanged on failure. error may be NULL.
 */
LU_API lu_status lu_package_encode_reflected_property_stream(
    const lu_package* package, const lu_property_stream_desc* desc,
    const lu_reflected_property_rule* rules, size_t rule_count, uint8_t** out_data,
    size_t* out_size, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
