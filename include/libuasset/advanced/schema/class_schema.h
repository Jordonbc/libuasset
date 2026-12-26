#ifndef LIBUASSET_ADVANCED_SCHEMA_CLASS_SCHEMA_H
#define LIBUASSET_ADVANCED_SCHEMA_CLASS_SCHEMA_H

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Caller-owned registry of declarative external class native-field layouts.
 *
 * Built-in class serializers stay in the library. Asset/plugin classes whose
 * native layout is known to the caller can be registered here as an ordered
 * field list with class-path and FileVersionUE5 range dispatch. Decoding is
 * read-only: layouts describe how many native bytes are understood and any
 * allowed unknown prefix/tail bytes remain preserved and reported.
 */
typedef struct uasset_class_schema_registry uasset_class_schema_registry;

/** Owned decoded custom class payload result. */
typedef struct uasset_class_object_decode uasset_class_object_decode;

/** Kind of one declarative native field. */
typedef enum uasset_class_field_kind {
    /** Unset/invalid kind. */
    UASSET_CLASS_FIELD_UNKNOWN = 0,
    /** 1-byte unsigned integer. */
    UASSET_CLASS_FIELD_UINT8 = 1,
    /** 1-byte signed integer. */
    UASSET_CLASS_FIELD_INT8 = 2,
    /** 2-byte unsigned integer in package byte order. */
    UASSET_CLASS_FIELD_UINT16 = 3,
    /** 2-byte signed integer in package byte order. */
    UASSET_CLASS_FIELD_INT16 = 4,
    /** 4-byte unsigned integer in package byte order. */
    UASSET_CLASS_FIELD_UINT32 = 5,
    /** 4-byte signed integer in package byte order. */
    UASSET_CLASS_FIELD_INT32 = 6,
    /** 8-byte unsigned integer in package byte order. */
    UASSET_CLASS_FIELD_UINT64 = 7,
    /** 8-byte signed integer in package byte order. */
    UASSET_CLASS_FIELD_INT64 = 8,
    /** IEEE binary32 value in package byte order. */
    UASSET_CLASS_FIELD_FLOAT32 = 9,
    /** IEEE binary64 value in package byte order. */
    UASSET_CLASS_FIELD_FLOAT64 = 10,
    /** strict 32-bit archive boolean (0/1 only). */
    UASSET_CLASS_FIELD_BOOL32 = 11,
    /** validated 8-byte FName reference. */
    UASSET_CLASS_FIELD_FNAME = 12,
    /** length-prefixed FString (decoded text exposed separately). */
    UASSET_CLASS_FIELD_FSTRING = 13,
    /** validated 4-byte signed package index. */
    UASSET_CLASS_FIELD_PACKAGE_REF = 14,
    /** script/marker boundary marker: skips to the frame native tail. */
    UASSET_CLASS_FIELD_TAGGED_STREAM_BOUNDARY = 15,
    /** recursive named layout. */
    UASSET_CLASS_FIELD_NESTED_LAYOUT = 16
} uasset_class_field_kind;

/** Declarative native field descriptor. */
typedef struct uasset_class_layout_field {
    /** UTF-8 field name; required except for TAGGED_STREAM_BOUNDARY. */
    const char* name;
    /** uasset_class_field_kind. */
    uint32_t kind;
    /** Number of consecutive elements (>=1); fixed array repetition. */
    uint32_t repeat_count;
    /** Named nested layout for NESTED_LAYOUT; NULL otherwise. */
    const char* nested_layout_name;
} uasset_class_layout_field;

/** Class-to-layout dispatch registration with FileVersionUE5 range. */
typedef struct uasset_class_layout_registration {
    /** Must be sizeof(uasset_class_layout_registration). */
    uint32_t struct_size;
    /** Exact resolved class path text, e.g. "/Script/Module.Class". */
    const char* class_path;
    /** Registered layout name. */
    const char* layout_name;
    /** Inclusive minimum FileVersionUE5; 0 or negative means no lower bound. */
    int32_t min_ue5;
    /** Inclusive maximum FileVersionUE5; 0 or negative means no upper bound. */
    int32_t max_ue5;
    /** Allow unexplained bytes between decoded prefix fields and script range. */
    uint8_t allow_opaque_prefix;
    /** Allow unexplained bytes after decoded fields at payload end. */
    uint8_t allow_opaque_tail;
    /** Reserved, zero. */
    uint8_t reserved[2];
} uasset_class_layout_registration;

/** Summary of a decoded custom class payload. */
typedef struct uasset_class_object_decode_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Export table index. */
    uint32_t export_index;
    /** Export class package index. */
    int32_t class_ref;
    /** Raw stored export object flags. */
    uint32_t object_flags;
    /** uasset_object_payload_family from generic framing. */
    uint32_t family;
    /** Number of decoded field nodes (including nested nodes). */
    uint32_t field_count;
    /** FileVersionUE5 used for version dispatch. */
    uint32_t version_ue5;
    /** Matched registration minimum UE5 value (0 = unbounded). */
    int32_t min_ue5;
    /** Matched registration maximum UE5 value (0 = unbounded). */
    int32_t max_ue5;
    /** Export payload byte length. */
    uint64_t payload_size;
    /** Tagged script stream offset relative to payload. */
    uint64_t script_offset;
    /** Tagged script stream byte length. */
    uint64_t script_size;
    /** Frame native tail offset (after script+marker). */
    uint64_t native_tail_offset;
    /** Frame native tail byte length. */
    uint64_t native_tail_size;
    /** Opaque prefix offset relative to payload. */
    uint64_t opaque_prefix_offset;
    /** Opaque prefix byte length. */
    uint64_t opaque_prefix_size;
    /** Opaque trailing offset relative to payload. */
    uint64_t opaque_tail_offset;
    /** Opaque trailing byte length. */
    uint64_t opaque_tail_size;
    /** Lazy GUID words in native byte order. */
    uint32_t lazy_guid_words[4];
    /** Nonzero when the frame has a validated script block. */
    uint8_t has_script_block;
    /** Nonzero when the frame has a validated lazy marker. */
    uint8_t has_lazy_marker;
    /** Nonzero when the lazy marker carried a GUID. */
    uint8_t has_lazy_guid;
    /** Nonzero for a class default object frame. */
    uint8_t is_class_default_object;
    /** Nonzero when the matched registration allows opaque tail bytes. */
    uint8_t allow_opaque_tail;
    /** Nonzero when the matched registration allows opaque prefix bytes. */
    uint8_t allow_opaque_prefix;
    /** Reserved, zero. */
    uint8_t reserved[2];
} uasset_class_object_decode_info;

/** One decoded native field occurrence. */
typedef struct uasset_class_decoded_field_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_class_field_kind. */
    uint32_t kind;
    /** Field descriptor ordinal within its containing layout. */
    uint32_t field_index;
    /** Parent field node index (NESTED_LAYOUT node) or UINT32_MAX. */
    uint32_t parent_field;
    /** Recursion depth (0 for top-level layout fields). */
    uint32_t depth;
    /** Repetition ordinal of this descriptor (0-based). */
    uint32_t repeat_index;
    /** Validated package index for PACKAGE_REF; zero otherwise. */
    int32_t package_ref;
    /** Field start offset relative to export payload. */
    uint64_t offset;
    /** Field consumed byte length. */
    uint64_t size;
    /** Unsigned integer/bool value for unsigned kinds. */
    uint64_t unsigned_value;
    /** Signed integer value for signed kinds and PACKAGE_REF. */
    int64_t signed_value;
    /** Floating-point value for FLOAT32/FLOAT64. */
    double floating_value;
    /** FName value for FNAME. */
    uasset_name_ref name_ref;
    /** Boolean value for BOOL32. */
    uint8_t bool_value;
    /** Nonzero when name_ref is populated. */
    uint8_t has_name_ref;
    /** Nonzero when package_ref is populated. */
    uint8_t has_package_ref;
    /** Nonzero when a decoded FString payload is available. */
    uint8_t has_string;
    /** Reserved, zero. */
    uint8_t reserved[4];
} uasset_class_decoded_field_info;

/** Creates an empty class layout registry. Release with uasset_class_schema_registry_release. */
UASSET_API uasset_class_schema_registry* uasset_class_schema_registry_create(uasset_error* error);

/**
 * Registers one named declarative layout.
 *
 * field_count must be bounded (128 max) and names must be unique within the
 * layout; boundary markers are only valid in top-level use. Errors return
 * UASSET_ERROR_INVALID_ARGUMENT without modifying existing registrations.
 */
UASSET_API uasset_status uasset_class_schema_registry_register_layout(uasset_class_schema_registry* registry,
                                                          const char* layout_name,
                                                          const uasset_class_layout_field* fields,
                                                          uint32_t field_count, uasset_error* error);

/**
 * Registers a class-path/version range dispatch entry using a registered layout.
 *
 * Overlapping version ranges for the same exact class path are rejected.
 */
UASSET_API uasset_status uasset_class_schema_registry_register_class(
    uasset_class_schema_registry* registry, const uasset_class_layout_registration* registration,
    uasset_error* error);

/** Releases a class schema registry. NULL is accepted. */
UASSET_API void uasset_class_schema_registry_release(uasset_class_schema_registry* registry);

/**
 * Dispatches by resolved class path and FileVersionUE5, validates the generic
 * payload frame, and decodes the matching declarative native layout.
 *
 * Unknown/unmatched class or version returns UASSET_ERROR_UNSUPPORTED_OPERATION.
 * Field overrun, invalid values or unexplained bytes without the matching
 * opaque allowance return UASSET_ERROR_MALFORMED_PROPERTY. Opaque allowed regions
 * are reported by offset/size and never modified. On failure *out_decode is
 * unchanged. Release success with uasset_class_object_decode_release.
 */
UASSET_API uasset_status uasset_package_decode_class_layout(const uasset_package* package,
                                                const uasset_class_schema_registry* registry,
                                                uint32_t export_index,
                                                uasset_class_object_decode** out_decode,
                                                uasset_error* error);

/** Copies the decode summary. */
UASSET_API uasset_status uasset_class_object_decode_get_info(const uasset_class_object_decode* decode,
                                                 uasset_class_object_decode_info* out_info,
                                                 uasset_error* error);

/** Copies the resolved class path text. */
UASSET_API uasset_status uasset_class_object_decode_get_class_path(const uasset_class_object_decode* decode,
                                                       uasset_string* out, uasset_error* error);

/** Copies the matched layout name. */
UASSET_API uasset_status uasset_class_object_decode_get_layout_name(const uasset_class_object_decode* decode,
                                                        uasset_string* out, uasset_error* error);

/** Returns the number of decoded field nodes. */
UASSET_API uint32_t uasset_class_object_decode_field_count(const uasset_class_object_decode* decode);

/** Copies one decoded field node record. */
UASSET_API uasset_status uasset_class_object_decode_get_field(const uasset_class_object_decode* decode,
                                                  uint32_t field_ordinal,
                                                  uasset_class_decoded_field_info* out,
                                                  uasset_error* error);

/** Copies the UTF-8 descriptor name of one decoded field node. */
UASSET_API uasset_status uasset_class_object_decode_get_field_name(const uasset_class_object_decode* decode,
                                                       uint32_t field_ordinal, uasset_string* out,
                                                       uasset_error* error);

/** Copies the decoded UTF-8 FString value of a FSTRING field node. */
UASSET_API uasset_status uasset_class_object_decode_get_field_string(const uasset_class_object_decode* decode,
                                                         uint32_t field_ordinal, uasset_string* out,
                                                         uasset_error* error);

/** Releases a decoded class layout result. NULL is accepted. */
UASSET_API void uasset_class_object_decode_release(uasset_class_object_decode* decode);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_SCHEMA_CLASS_SCHEMA_H */
