// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_OBJECTS_OBJECT_PAYLOAD_H
#define LIBUASSET_ADVANCED_OBJECTS_OBJECT_PAYLOAD_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/property_stream_write.h>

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
typedef struct uasset_object_payload uasset_object_payload;

/** Family of an export object inferred from its class path and flags. */
typedef enum uasset_object_payload_family {
    /** Class path could not be resolved to a documented family. */
    UASSET_OBJECT_PAYLOAD_UNKNOWN = 0,
    /** Exact ordinary CoreUObject.Object. */
    UASSET_OBJECT_PAYLOAD_OBJECT = 1,
    /** Exact CoreUObject.Class object (class_index 0 or verified import). */
    UASSET_OBJECT_PAYLOAD_EXACT_UCLASS = 2,
    /** Class-derived object (including Engine.BlueprintGeneratedClass). */
    UASSET_OBJECT_PAYLOAD_CLASS = 3,
    /** CoreUObject.ScriptStruct schema object. */
    UASSET_OBJECT_PAYLOAD_STRUCT = 4,
    /** CoreUObject.Function object. */
    UASSET_OBJECT_PAYLOAD_FUNCTION = 5,
    /** UEnum/UUserDefinedEnum family object (reflected tags only). */
    UASSET_OBJECT_PAYLOAD_ENUM = 6,
    /** Exact CoreUObject.Field object. */
    UASSET_OBJECT_PAYLOAD_FIELD = 7
} uasset_object_payload_family;

/**
 * Framing classification of one export's serialized payload.
 *
 * Classification never fails for malformed or unsupported payloads: callers
 * receive UASSET_OK plus a state and a diagnostic record describing the
 * underlying decode error.
 */
typedef enum uasset_export_payload_state {
    /** Frame decoded (script stream validated, lazy marker read); no opaque tail. */
    UASSET_EXPORT_PAYLOAD_DECODED = 0,
    /** Frame decoded; trailing native bytes are preserved but not interpreted. */
    UASSET_EXPORT_PAYLOAD_DECODED_OPAQUE_TAIL = 1,
    /** Export payload has zero serialized bytes. */
    UASSET_EXPORT_PAYLOAD_EMPTY = 2,
    /** Framing version or layout is unsupported (non-UE5 or unproven legacy frame). */
    UASSET_EXPORT_PAYLOAD_UNSUPPORTED_FRAMING = 3,
    /** Required package context is missing (for example no authoritative script offsets). */
    UASSET_EXPORT_PAYLOAD_MISSING_CONTEXT = 4,
    /** Payload bytes violate the documented framing rules. */
    UASSET_EXPORT_PAYLOAD_MALFORMED = 5
} uasset_export_payload_state;

/**
 * Native object structure support for one export.
 *
 * Reports whether the documented UStruct-family native layout decoder can
 * interpret the export. Class-specific native layouts that specs do not define
 * (for example AnimBlueprint, ControlRig, RigHierarchy, RigVMLink or
 * MapBuildDataRegistry exports) classify as UNSUPPORTED_CLASS rather than being
 * forced through a wrong decoder.
 */
typedef enum uasset_export_native_support {
    /** Native UStruct-family layout decoded for this export. */
    UASSET_EXPORT_NATIVE_SUPPORTED = 0,
    /** Class path has no verified native layout decoder. */
    UASSET_EXPORT_NATIVE_UNSUPPORTED_CLASS = 1,
    /** Export is not a non-CDO UStruct-family object frame. */
    UASSET_EXPORT_NATIVE_WRONG_FRAME = 2,
    /** Payload framing or native fields are malformed. */
    UASSET_EXPORT_NATIVE_MALFORMED = 3
} uasset_export_native_support;

/**
 * Public framing record. All offsets are relative to the export payload start.
 *
 * For an export flagged as a class default object no lazy-object GUID marker
 * is expected: marker_size is zero. An exact UClass export has no script
 * block; its marker begins at byte zero. For other objects the marker follows
 * the script stream. Bytes before script_offset and at or after
 * native_tail_offset remain opaque and are never scanned or interpreted.
 */
typedef struct uasset_object_payload_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_object_payload_family. */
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
} uasset_object_payload_info;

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
 * Unsupported class/version combinations return UASSET_ERROR_UNSUPPORTED_OPERATION.
 * Malformed known framing returns UASSET_ERROR_MALFORMED_PROPERTY. On failure
 * *out_payload is unchanged. On success release with uasset_object_payload_release.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_object_payload(const uasset_package* package,
                                                              uint32_t export_index,
                                                              uasset_object_payload** out_payload,
                                                              uasset_error* error);

/**
 * Classifies one export's serialized payload framing without failing on
 * unsupported or malformed data.
 *
 * Reuses the same framing rules as uasset_package_decode_object_payload and
 * reports UASSET_OK with a classified state for every valid export index.
 * States:
 * - EMPTY: the export payload has zero bytes;
 * - DECODED: the frame decoded with no trailing native bytes;
 * - DECODED_OPAQUE_TAIL: the frame decoded with preserved opaque tail bytes;
 * - UNSUPPORTED_FRAMING: non-UE5 package or unproven legacy frame layout;
 * - MISSING_CONTEXT: required package context is absent, for example an
 *   ordinary object without authoritative script offsets;
 * - MALFORMED: payload bytes violate documented framing rules.
 * out_detail receives the underlying decode error for UNSUPPORTED_FRAMING,
 * MISSING_CONTEXT and MALFORMED; it is cleared (code UASSET_OK) for EMPTY,
 * DECODED and DECODED_OPAQUE_TAIL. out_info receives the framing record when
 * the frame decoded (it is unchanged otherwise). out_state is required. error
 * reports this call's own invalid-argument or internal failures and is distinct
 * from out_detail. Outputs are unchanged when UASSET_OK is not returned.
 */
UASSET_API uasset_status uasset_package_classify_export_payload(
    const uasset_package* package, uint32_t export_index, uasset_export_payload_state* out_state,
    uasset_object_payload_info* out_info, uasset_error* out_detail, uasset_error* error);

/**
 * Classifies native object structure support for one export.
 *
 * Runs the documented UStruct-family native layout decoder and maps its
 * outcome: SUPPORTED when decoded; UNSUPPORTED_CLASS when the export class has
 * no verified native layout (including class-specific families whose native
 * framing is not specified); WRONG_FRAME for class default objects, unsupported
 * framing versions or unproven legacy layouts; MALFORMED for malformed payload
 * or native fields. The probe discards the decoded snapshot. out_support is
 * required. error is set for invalid arguments or internal failures;
 * an unsupported or malformed classification still returns UASSET_OK.
 */
UASSET_API uasset_status uasset_package_classify_export_native_support(
    const uasset_package* package, uint32_t export_index, uasset_export_native_support* out_support,
    uasset_error* error);

/** Copies the snapshot's framing record. out is unchanged on error. */
UASSET_API uasset_status uasset_object_payload_get_info(const uasset_object_payload* payload,
                                                        uasset_object_payload_info* out_info,
                                                        uasset_error* error);

/**
 * Copies the resolved class path text (UTF-8) for the export.
 *
 * An exact UClass selected by class_index 0 has an empty class path. error may
 * be NULL. The returned string is owned by the library; release it with
 * uasset_string_release. out remains unchanged on error.
 */
UASSET_API uasset_status uasset_object_payload_get_class_path(const uasset_object_payload* payload,
                                                              uasset_string* out,
                                                              uasset_error* error);

/**
 * Borrows the opaque native prefix bytes before the tagged script stream.
 *
 * The view is valid until the payload snapshot is released. Empty prefix
 * returns NULL/0. Outputs are unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_object_payload_get_prefix_bytes(
    const uasset_object_payload* payload, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Borrows the validated tagged script-property stream bytes.
 *
 * Exact UClass exports have no script block and return NULL/0. The view is
 * valid until the payload snapshot is released. Outputs are unchanged on
 * failure. error may be NULL.
 */
UASSET_API uasset_status uasset_object_payload_get_script_bytes(
    const uasset_object_payload* payload, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Borrows the validated lazy-object GUID marker bytes.
 *
 * Exports without a marker (for example class default objects) return NULL/0.
 * The view is valid until the payload snapshot is released. Outputs are
 * unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_object_payload_get_marker_bytes(
    const uasset_object_payload* payload, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Borrows opaque trailing native bytes after the script/marker frame.
 *
 * The bytes are never interpreted as tags or class-specific fields. Empty
 * tail returns NULL/0. The view is valid until the payload snapshot is
 * released. Outputs are unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_object_payload_get_native_tail_bytes(
    const uasset_object_payload* payload, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Borrows the complete exact export payload bytes.
 *
 * The view covers prefix, script, marker and native tail in stored order and
 * is valid until the payload snapshot is released. Outputs are unchanged on
 * failure. error may be NULL.
 */
UASSET_API uasset_status uasset_object_payload_get_payload_bytes(
    const uasset_object_payload* payload, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** One caller-supplied lazy GUID remap entry for read-side classification. */
typedef struct uasset_lazy_guid_remap_entry {
    /** Source GUID words in native word order (matching info.lazy_guid_words). */
    uint32_t from_words[4];
    /** Target GUID words; must not be all zero. */
    uint32_t to_words[4];
} uasset_lazy_guid_remap_entry;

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
UASSET_API uasset_status uasset_object_payload_classify_guid_remap(
    const uasset_object_payload* payload, const uasset_lazy_guid_remap_entry* entries,
    uint32_t entry_count, uint32_t out_words[4], uint8_t* out_remapped, uint32_t* out_entry_index,
    uasset_error* error);

/** Releases a payload snapshot. NULL is accepted. */
UASSET_API void uasset_object_payload_release(uasset_object_payload* payload);

/** Per-entry filtering rule for reflected property-set emission. */
typedef enum uasset_reflected_property_rule_flag {
    /** Omit the property entirely (for example transient/duplicate-transient). */
    UASSET_REFLECTED_RULE_TRANSIENT = 1U,
    /** Omit the property when its encoded value equals default_value. */
    UASSET_REFLECTED_RULE_OMIT_IF_EQUAL = 2U,
    /** Emit a zero-value SkippedSerialize tag when equal to default_value. */
    UASSET_REFLECTED_RULE_SKIP_IF_EQUAL = 4U
} uasset_reflected_property_rule_flag;

/** One reflected-property filtering rule aligned with uasset_property_stream_desc.entries. */
typedef struct uasset_reflected_property_rule {
    /** Zero or one uasset_reflected_property_rule_flag value. */
    uint32_t flags;
    /** Caller-encoded exact default value bytes for equality comparison. */
    const uint8_t* default_value;
    /** Byte length of default_value. */
    size_t default_value_size;
} uasset_reflected_property_rule;

/**
 * Safe-case UObject/UClass export payload composition request.
 *
 * The payload is assembled in stored order as:
 * prefix bytes (opaque native fields before Super::Serialize)
 * + optional tagged script stream encoded with uasset_property_stream_desc
 * + optional lazy-object GUID marker (4-byte bool plus optional 16-byte GUID)
 * + tail bytes (opaque native fields after the script/marker frame).
 *
 * For an ordinary UObject or UClass export request has_script=1 with a
 * class_stream=1 descriptor (UE5 >= 1011) and include_marker=1. For an exact
 * UClass::StaticClass() export request has_script=0 and include_marker=1 with
 * an empty prefix so the marker starts at payload byte zero. For a CDO body
 * request include_marker=0; no lazy marker is emitted. Class-specific native
 * fields remain opaque prefix/tail bytes.
 */
typedef struct uasset_object_payload_compose_desc {
    /** Size of this structure; must equal sizeof(uasset_object_payload_compose_desc). */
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
    const uasset_property_stream_desc* stream;
    /** Preencoded complete tagged script bytes; required when has_script is 2. */
    const uint8_t* preencoded_script;
    /** Byte length of preencoded_script. */
    size_t preencoded_script_size;
    /** Opaque native tail bytes; may be NULL only when tail_size is zero. */
    const uint8_t* tail;
    /** Byte length of tail. */
    size_t tail_size;
} uasset_object_payload_compose_desc;

/**
 * Composes one complete object export payload using the stored package byte
 * order and versions.
 *
 * The script stream is encoded by uasset_package_encode_property_stream (the
 * canonical tag/type-tree encoder). Prefix and tail bytes are preserved
 * verbatim and never parsed. The marker uses the package byte order; a
 * has_lazy_guid marker must carry a nonzero GUID. Output is an independent
 * buffer released with uasset_buffer_release. On failure both outputs remain
 * unchanged and no package state is modified. error may be NULL.
 *
 * This composer does not interpret class-specific native fields, does not
 * synthesize UStruct/UClass/UFunction schema or bytecode fields, and does not
 * update export table offsets; callers place the result with
 * uasset_package_set_export_payload using the composed script range.
 */
UASSET_API uasset_status uasset_package_encode_object_payload(
    const uasset_package* package, const uasset_object_payload_compose_desc* desc,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Encodes a reflected property stream after applying caller-supplied logical
 * property-set rules in schema order.
 *
 * entries in desc are already in target schema/ordered emission order; this
 * function does not reorder tags. rules may be NULL only when rule_count is
 * zero, in which case all entries pass through unchanged. Otherwise rule_count
 * must equal desc->entry_count. For each aligned entry:
 * - TRANSIENT drops the entry without validating/emitting it;
 * - OMIT_IF_EQUAL drops it when value_size equals default_value_size and
 * the bytes match;
 * - SKIP_IF_EQUAL emits a zero-value tag with SkippedSerialize set when the
 * bytes match (existing BoolTrue/native flags are cleared for the skipped
 * tag);
 * - otherwise the original entry is emitted unchanged.
 * The emitted stream is encoded by uasset_package_encode_property_stream using
 * stored package versions and byte order. Default bytes are compared exactly
 * as encoded; container delta semantics remain caller-owned. Outputs remain
 * unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_reflected_property_stream(
    const uasset_package* package, const uasset_property_stream_desc* desc,
    const uasset_reflected_property_rule* rules, size_t rule_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_OBJECTS_OBJECT_PAYLOAD_H */
