// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_FTEXT_H
#define LIBUASSET_ADVANCED_PROPERTY_FTEXT_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/values.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Tri-state layout gate values supplied to FText decoders.
 *
 * ZERO (auto) resolves a gate only where specified data unambiguously determines
 * the layout and otherwise returns UASSET_ERROR_SCHEMA_UNRESOLVED. ONE selects the
 * absent layout; TWO selects the present layout. Public callers use 1 or 2 for
 * gates whose specification ordinal is not enumerated.
 */
#define UASSET_FTEXT_GATE_AUTO 0U
#define UASSET_FTEXT_GATE_ABSENT 1U
#define UASSET_FTEXT_GATE_PRESENT 2U

/**
 * Optional caller callback overriding the built-in NamedFormat argument-key
 * codec (an FString sorted string-keyed map per specification U-001).
 *
 * When no hook is supplied, keys are decoded and validated as FString values.
 * The callback receives the remaining bytes at the key position and must set
 * consumed to the exact positive number of bytes read (at most available_size)
 * and out_key_text to an owned NUL-terminated UTF-8 string allocated with
 * malloc-compatible storage. On success the library adopts out_key_text and
 * releases it with uasset_string_release; on error out_key_text, if set, is also
 * released by the library. The callback must not throw. error may be NULL.
 */
typedef uasset_status (*uasset_ftext_named_format_key_decoder)(void* user_data, const uint8_t* data,
                                                               size_t available_size,
                                                               size_t* consumed,
                                                               uasset_string* out_key_text,
                                                               uasset_error* error);

/** Caller-supplied NamedFormat argument-key schema hook. */
typedef struct uasset_ftext_named_format_hook {
    /** Size of this structure in bytes, set by the caller (0 or sizeof). */
    uint32_t struct_size;
    /** Opaque caller pointer passed unchanged to decode; lifetime caller-owned. */
    void* user_data;
    /** Required callback when this hook is supplied. */
    uasset_ftext_named_format_key_decoder decode;
} uasset_ftext_named_format_hook;

/**
 * Caller-supplied FText layout gates for external-schema resolution.
 *
 * Gates not relevant to the selected history or argument type are ignored.
 * struct_size must be 0 or at least sizeof(uasset_ftext_decode_gates); zeroed
 * fields mean auto. Valid values are 0..2.
 */
typedef struct uasset_ftext_decode_gates {
    /** Size of this structure in bytes, set by the caller. */
    uint32_t struct_size;
    /** Pre-FTEXT_HISTORY top-level Namespace/Key presence (pre-368 only). */
    uint8_t legacy_namespace_key;
    /** ArgumentFormat/FormatArgumentData ArgumentName is FString (1) or FText (2).
     * The specification names VER_UE4_K2NODE_VAR_REFERENCEGUIDS without
     * enumerating its ordinal, so auto returns UASSET_ERROR_SCHEMA_UNRESOLVED. */
    uint8_t argument_name_is_fstring;
    /** FFormatArgumentData Type byte is serialized (absent assumes Text). The
     * specification names FEditorObjectVersion::TextFormatArgumentDataIsVariant
     * without enumerating its ordinal, so auto returns UASSET_ERROR_SCHEMA_UNRESOLVED. */
    uint8_t argument_data_has_variant_type;
    /** FFormatArgumentData Int width: absent = 32-bit, present = 64-bit.
     * Specification 12.3 section 1.5 gives the gate value
     * FUE5ReleaseStreamObjectVersion::TextFormatArgumentData64bitSupport (12),
     * but the custom-version GUID is not enumerated in the specifications, so
     * auto returns SCHEMA_UNRESOLVED for Int arguments. */
    uint8_t argument_data_int64_support;
    /** FNumberFormattingOptions AlwaysSign bool is serialized. The
     * specification names FEditorObjectVersion::AddedAlwaysSignNumberFormattingOption
     * without enumerating its ordinal, so auto returns UASSET_ERROR_SCHEMA_UNRESOLVED. */
    uint8_t options_always_sign;
    /** AsCurrency stores a leading CurrencyCode FString. The specification names
     * VER_UE4_ADDED_CURRENCY_CODE_TO_FTEXT without enumerating its ordinal, so
     * auto returns UASSET_ERROR_SCHEMA_UNRESOLVED. */
    uint8_t currency_code_present;
    /** FFormatArgumentData UInt width: absent = 32-bit, present = 64-bit.
     * Specification 12.3 section 1.5 omits a UInt width row, so auto always
     * returns SCHEMA_UNRESOLVED and callers must select the layout explicitly. */
    uint8_t argument_data_uint64_support;
    /** Reserved padding; must be zero. */
    uint8_t reserved[7];
    /** Optional NamedFormat key codec override; NULL uses FString keys. */
    const uasset_ftext_named_format_hook* named_format_hook;
} uasset_ftext_decode_gates;

/**
 * Decode one standalone FText record from a bounded buffer into a value
 * snapshot.
 *
 * The package supplies stored versions, byte order, names and reference
 * tables. gates may be NULL (all auto); for pre-FTEXT_HISTORY packages the
 * caller must explicitly supply legacy_namespace_key because the namespace/
 * key gate ordinal is not enumerated. gates->named_format_hook may be NULL;
 * without it NamedFormat arguments are decoded as FString keys and re-sorted
 * case-sensitively, while a supplied hook overrides key decoding. Decoding consumes exactly
 * one FText record and reports its encoded size in consumed without requiring
 * the input to end there. Nested FText values inherit the same gates and hook.
 * Unknown histories, unresolved gates and unsupported arguments return
 * UASSET_ERROR_SCHEMA_UNRESOLVED. On success release the snapshot with
 * uasset_property_value_release; outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_package_decode_ftext_value(const uasset_package* package,
                                                           const uint8_t* data, size_t size,
                                                           const uasset_ftext_decode_gates* gates,
                                                           uasset_property_value** out_value,
                                                           size_t* consumed, uasset_error* error);

/**
 * Read one plain tagged TextProperty by ordinal from a caller-verified stream
 * and decode it with the supplied gates/hook. Modern and legacy tag
 * generations are accepted. The resulting snapshot is relative to the
 * property value region and carries the property name. On error out_value is
 * unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_get_ftext_property_value(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_ftext_decode_gates* gates, uasset_property_value** out_value, uasset_error* error);

/**
 * Decoded FNumberFormattingOptions record.
 *
 * The AlwaysSign field is present only when the stored
 * FEditorObjectVersion is at least AddedAlwaysSignNumberFormattingOption.
 * The specification does not enumerate that numeric gate (U-009), so the
 * caller supplies whether the field is serialized; the library never
 * guesses it from unrelated versions.
 */
typedef struct uasset_number_formatting_options {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored AlwaysSign value when always_sign_serialized is nonzero. */
    uint8_t always_sign;
    /** Stored UseGrouping value. */
    uint8_t use_grouping;
    /** Stored rounding mode 0..6. */
    uint8_t rounding_mode;
    /** Nonzero when the AlwaysSign field was serialized. */
    uint8_t always_sign_serialized;
    /** Stored MinimumIntegralDigits. */
    int32_t minimum_integral_digits;
    /** Stored MaximumIntegralDigits. */
    int32_t maximum_integral_digits;
    /** Stored MinimumFractionalDigits. */
    int32_t minimum_fractional_digits;
    /** Stored MaximumFractionalDigits. */
    int32_t maximum_fractional_digits;
} uasset_number_formatting_options;

/**
 * Encode one FNumberFormattingOptions record into a caller buffer.
 *
 * Uses the package byte order and options->always_sign_serialized as the
 * AlwaysSign presence flag. always_sign and use_grouping must be 0 or 1,
 * rounding_mode in 0..6, and size must exactly match the encoded record
 * (21 bytes, or 25 bytes when AlwaysSign is serialized). out_data is
 * unchanged on error. error may be NULL.
 */
UASSET_API uasset_status uasset_ftext_encode_number_formatting_options(
    const uasset_package* package, const uasset_number_formatting_options* options,
    uint8_t* out_data, size_t size, uasset_error* error);

/**
 * Validate and re-emit one standalone top-level FText record.
 *
 * The record is decoded with the supplied gates (auto gates require caller
 * selection where unresolved) using the package byte order, then its exact
 * consumed wire bytes are copied into a newly allocated buffer. Copying the
 * validated original bytes preserves the stored representation (flags,
 * history form and string encodings) without normalization. Release out_data
 * with uasset_buffer_release; outputs remain unchanged on error. error may be NULL.
 */
UASSET_API uasset_status uasset_ftext_encode_record(const uasset_package* package,
                                                    const uint8_t* data, size_t size,
                                                    const uasset_ftext_decode_gates* gates,
                                                    uint8_t** out_data, size_t* out_size,
                                                    size_t* consumed, uasset_error* error);

/** Decode one standalone FFormatArgumentValue into a snapshot. */
UASSET_API uasset_status uasset_package_decode_ftext_argument_value(
    const uasset_package* package, const uint8_t* data, size_t size,
    const uasset_ftext_decode_gates* gates, uasset_property_value** out_value, size_t* consumed,
    uasset_error* error);

/**
 * Decode one standalone FFormatArgumentData into a snapshot.
 *
 * The gates argument_name_is_fstring, argument_data_has_variant_type,
 * argument_data_int64_support and argument_data_uint64_support select the
 * layout when stored versions cannot prove it. Gates whose specification
 * ordinal is not enumerated must be supplied explicitly; auto returns
 * UASSET_ERROR_SCHEMA_UNRESOLVED rather than guessing. consumed reports bytes read.
 */
UASSET_API uasset_status uasset_package_decode_ftext_argument_data(
    const uasset_package* package, const uint8_t* data, size_t size,
    const uasset_ftext_decode_gates* gates, uasset_property_value** out_value, size_t* consumed,
    uasset_error* error);

/** ETextFlag bits from specification 12.3 section 1.2. */
enum uasset_ftext_flag {
    UASSET_FTEXT_FLAG_TRANSIENT = 0x01U,
    UASSET_FTEXT_FLAG_CULTURE_INVARIANT = 0x02U,
    UASSET_FTEXT_FLAG_CONVERTED_PROPERTY = 0x04U,
    UASSET_FTEXT_FLAG_IMMUTABLE = 0x08U,
    UASSET_FTEXT_FLAG_INITIALIZED_FROM_STRING = 0x10U
};

/** All defined ETextFlag bits. */
#define UASSET_FTEXT_FLAG_KNOWN_MASK 0x1fU

/** Save-only flags masked to zero in persistent archives. */
#define UASSET_FTEXT_FLAG_SAVE_ONLY_MASK                                                           \
    (UASSET_FTEXT_FLAG_CONVERTED_PROPERTY | UASSET_FTEXT_FLAG_INITIALIZED_FROM_STRING)

/** ETextHistoryType stored in the top-level FText byte (-1 is None). */
enum uasset_ftext_history_type {
    UASSET_FTEXT_HISTORY_NONE = -1,
    UASSET_FTEXT_HISTORY_BASE = 0,
    UASSET_FTEXT_HISTORY_NAMED_FORMAT = 1,
    UASSET_FTEXT_HISTORY_ORDERED_FORMAT = 2,
    UASSET_FTEXT_HISTORY_ARGUMENT_FORMAT = 3,
    UASSET_FTEXT_HISTORY_AS_NUMBER = 4,
    UASSET_FTEXT_HISTORY_AS_PERCENT = 5,
    UASSET_FTEXT_HISTORY_AS_CURRENCY = 6,
    UASSET_FTEXT_HISTORY_AS_DATE = 7,
    UASSET_FTEXT_HISTORY_AS_TIME = 8,
    UASSET_FTEXT_HISTORY_AS_DATE_TIME = 9,
    UASSET_FTEXT_HISTORY_TRANSFORM = 10,
    UASSET_FTEXT_HISTORY_STRING_TABLE_ENTRY = 11,
    UASSET_FTEXT_HISTORY_TEXT_GENERATOR = 12
};

/** History payload selector for structured FText encoding. */
enum uasset_ftext_encode_history {
    /** Do not serialize a history; requires empty or culture-invariant text. */
    UASSET_FTEXT_ENCODE_HISTORY_NONE = -1,
    UASSET_FTEXT_ENCODE_HISTORY_BASE = 0,
    UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT = 1,
    UASSET_FTEXT_ENCODE_HISTORY_ORDERED_FORMAT = 2,
    UASSET_FTEXT_ENCODE_HISTORY_ARGUMENT_FORMAT = 3,
    UASSET_FTEXT_ENCODE_HISTORY_AS_NUMBER = 4,
    UASSET_FTEXT_ENCODE_HISTORY_AS_PERCENT = 5,
    UASSET_FTEXT_ENCODE_HISTORY_AS_CURRENCY = 6,
    UASSET_FTEXT_ENCODE_HISTORY_AS_DATE = 7,
    UASSET_FTEXT_ENCODE_HISTORY_AS_TIME = 8,
    UASSET_FTEXT_ENCODE_HISTORY_AS_DATE_TIME = 9,
    UASSET_FTEXT_ENCODE_HISTORY_TRANSFORM = 10,
    UASSET_FTEXT_ENCODE_HISTORY_STRING_TABLE_ENTRY = 11,
    UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR = 12
};

/** Opaque structured FText description for standalone encoding. */
typedef struct uasset_ftext_encode_desc uasset_ftext_encode_desc;

/** Create an owned FText encoding description with default None history. */
UASSET_API uasset_status uasset_ftext_encode_desc_create(uint32_t flags,
                                                         uasset_ftext_encode_desc** out,
                                                         uasset_error* error);

/** Release a description. NULL is accepted. */
UASSET_API void uasset_ftext_encode_desc_release(uasset_ftext_encode_desc* desc);

/** Set the history type and clear history payload fields. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_history(uasset_ftext_encode_desc* desc,
                                                              int32_t history, uasset_error* error);

/** Set the culture-invariant marker and optional FString for None history. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_none_invariant(
    uasset_ftext_encode_desc* desc, uint8_t has_string, const uasset_fstring_value* string,
    uasset_error* error);

/** Set Base history namespace/key/source strings; dev_notes may be NULL. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_base(uasset_ftext_encode_desc* desc,
                                                           const uasset_fstring_value* name_space,
                                                           const uasset_fstring_value* key,
                                                           const uasset_fstring_value* source,
                                                           const uasset_fstring_value* dev_notes,
                                                           uasset_error* error);

/** Set the nested FormatText FText bytes for Named/Ordered/ArgumentFormat. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_format_text(uasset_ftext_encode_desc* desc,
                                                                  const uint8_t* format_wire,
                                                                  size_t format_size,
                                                                  uasset_error* error);

/** Set OrderedFormat argument value wire records. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_ordered_arguments(
    uasset_ftext_encode_desc* desc, const uint8_t* const* values, const size_t* sizes,
    uint32_t count, uasset_error* error);

/** Set ArgumentFormat argument data wire records. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_argument_data(uasset_ftext_encode_desc* desc,
                                                                    const uint8_t* const* values,
                                                                    const size_t* sizes,
                                                                    uint32_t count,
                                                                    uasset_error* error);

/** Set NamedFormat pair wire records. Key wires are FString values encoded by
 * default and emitted in case-sensitive key-sorted order; an optional
 * uasset_ftext_decode_gates.named_format_hook overrides key validation. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_named_format(
    uasset_ftext_encode_desc* desc, const uint8_t* const* key_wires, const size_t* key_sizes,
    const uint8_t* const* value_wires, const size_t* value_sizes, uint32_t count,
    uasset_error* error);

/** Set AsCurrency CurrencyCode (present only with currency gate). */
UASSET_API uasset_status uasset_ftext_encode_desc_set_currency_code(
    uasset_ftext_encode_desc* desc, const uasset_fstring_value* currency, uasset_error* error);

/** Set the AsDate/AsTime/AsDateTime SourceDateTime int64 tick value. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_date_time(
    uasset_ftext_encode_desc* desc, int64_t ticks, uint8_t date_style, uint8_t time_style,
    const uasset_fstring_value* custom_pattern, const uasset_fstring_value* time_zone,
    const uasset_fstring_value* culture_name, uasset_error* error);

/** Set numeric history source value and options. Value wire is FFormatArgumentValue. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_number_common(
    uasset_ftext_encode_desc* desc, const uint8_t* source_value, size_t source_size,
    uint8_t has_options, const uasset_number_formatting_options* options,
    const uasset_fstring_value* culture_name, uasset_error* error);

/** Set Transform history nested source FText wire and transform type 0/1. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_transform(uasset_ftext_encode_desc* desc,
                                                                const uint8_t* source_wire,
                                                                size_t source_size,
                                                                uint8_t transform_type,
                                                                uasset_error* error);

/** Set StringTableEntry history table FName and key string. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_string_table(uasset_ftext_encode_desc* desc,
                                                                   uasset_name_ref table_id,
                                                                   const uasset_fstring_value* key,
                                                                   uasset_error* error);

/** Set TextGenerator history generator id and optional contents bytes. */
UASSET_API uasset_status uasset_ftext_encode_desc_set_text_generator(uasset_ftext_encode_desc* desc,
                                                                     uasset_name_ref generator_id,
                                                                     const uint8_t* contents,
                                                                     size_t contents_size,
                                                                     uasset_error* error);

/**
 * Encode one complete FText record from a structured description.
 *
 * Uses the package byte order, versions and name table. Version gates for
 * unresolved ordinals (argument name class, argument data widths, AlwaysSign,
 * CurrencyCode, delegate payload versions) must be supplied through gates and
 * fail closed with UASSET_ERROR_SCHEMA_UNRESOLVED in auto mode. Save-only flag bits
 * are masked on persistent save; unknown flag bits are rejected. The output
 * is allocated with malloc-compatible storage; release with uasset_buffer_release.
 * On any error both outputs remain unchanged.
 */
UASSET_API uasset_status uasset_package_encode_ftext(const uasset_package* package,
                                                     const uasset_ftext_encode_desc* desc,
                                                     const uasset_ftext_decode_gates* gates,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error);

/**
 * Apply documented persistent-save flag masking to stored FText flags.
 *
 * ConvertedProperty and InitializedFromString are masked to zero in a
 * persistent archive and restored in memory after save. Stored flags with
 * undefined bits are rejected as malformed; out_masked is unchanged on
 * error. error may be NULL.
 */
UASSET_API uasset_status uasset_ftext_mask_save_only_flags(uint32_t stored_flags,
                                                           uint32_t* out_masked,
                                                           uasset_error* error);

/**
 * Decode one FNumberFormattingOptions record from a bounded buffer.
 *
 * The record uses the package byte order. Both archive bools must be
 * exactly 0 or 1 and the rounding mode must be in 0..6. Trailing bytes are
 * allowed because the record may be embedded in an FText history; consumed
 * receives the exact number of bytes read. On error out is unchanged.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_ftext_decode_number_formatting_options(
    const uasset_package* package, const uint8_t* data, size_t size, uint8_t always_sign_serialized,
    uasset_number_formatting_options* out, size_t* consumed, uasset_error* error);

/** Immutable stored Base FText history, owned by the caller. Does not
 * perform localization lookup or format text. */
typedef struct uasset_ftext_base_value uasset_ftext_base_value;

/** A borrowed view into a stored Base history. All strings remain raw
 * FStrings, preserving the stored encoding. dev_notes is NULL when the
 * package's Fortnite custom version predates that field. Fields can be
 * inspected with uasset_fstring_get_view and must not be released separately. */
typedef struct uasset_ftext_base_view {
    uint32_t flags;
    const uasset_fstring_value* name_space;
    const uasset_fstring_value* key;
    const uasset_fstring_value* source;
    const uasset_fstring_value* dev_notes;
} uasset_ftext_base_view;

/** Read one tagged TextProperty with Base history by ordinal in a
 * caller-verified stream. The stored file/custom versions determine the
 * supported layout. Pre-history, None, non-Base and unknown histories are
 * rejected without decoding their contents. Out is unchanged on error. */
UASSET_API uasset_status uasset_package_get_ftext_base(uasset_package* package,
                                                       const uasset_tagged_stream_range* range,
                                                       uint32_t ordinal,
                                                       uasset_ftext_base_value** out,
                                                       uasset_error* error);

/** Get borrowed fields, valid until the Base value is released. Out is
 * unchanged on error. */
UASSET_API uasset_status uasset_ftext_base_get_view(const uasset_ftext_base_value* value,
                                                    uasset_ftext_base_view* out,
                                                    uasset_error* error);

/** Release a Base FText value returned by the library. NULL is accepted. */
UASSET_API void uasset_ftext_base_release(uasset_ftext_base_value* value);

/** Replace only the existing wire-size-matched source string in Base
 * history. Flags, namespace, key, DevNotes, tag and all other bytes are
 * unchanged. No localization tables are changed; use the normal package
 * writer to save. Any error leaves the export unchanged. */
UASSET_API uasset_status uasset_package_set_ftext_base_source(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_fstring_value* source, uasset_error* error);

/** Owned snapshot of explicit stored FText None history. No text is looked up,
 * synthesized or formatted by the library. */
typedef struct uasset_ftext_none_value uasset_ftext_none_value;

/** Stored flags and whether this version serializes the presence marker.
 * invariant_string is NULL when no string was stored, not when a stored FString
 * is empty. A non-NULL string is borrowed until the history is released. */
typedef struct uasset_ftext_none_view {
    uint32_t flags;
    uint8_t marker_serialized;
    const uasset_fstring_value* invariant_string;
} uasset_ftext_none_view;

/** Read only explicit None history from a plain TextProperty. The stored
 * FileVersionUE4 and Dev-Editor custom version determine the layout.
 * Other histories are rejected. Out remains unchanged on error. */
UASSET_API uasset_status uasset_package_get_ftext_none(uasset_package* package,
                                                       const uasset_tagged_stream_range* range,
                                                       uint32_t ordinal,
                                                       uasset_ftext_none_value** out,
                                                       uasset_error* error);

/** Read the immutable stored fields, without changing out on error. */
UASSET_API uasset_status uasset_ftext_none_get_view(const uasset_ftext_none_value* value,
                                                    uasset_ftext_none_view* out,
                                                    uasset_error* error);

/** Release the owned history. NULL is accepted. */
UASSET_API void uasset_ftext_none_release(uasset_ftext_none_value* value);

/** Replace an already-present invariant FString with a same-wire-size value.
 * Does not add a missing string, change flags/marker, or rewrite other bytes.
 * Failure leaves the export unchanged. */
UASSET_API uasset_status uasset_package_set_ftext_none_string(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_fstring_value* text, uasset_error* error);

/** Owned stored StringTableEntry FText history. It is independent of the
 * package lifetime; the TableId is a reference into the source name table. */
typedef struct uasset_ftext_table_value uasset_ftext_table_value;

/** Stored FText flags, table identifier and borrowed lossless key. No table
 * is resolved or loaded. Key remains valid until the history is released. */
typedef struct uasset_ftext_table_view {
    uint32_t flags;
    uasset_name_ref table_id;
    const uasset_fstring_value* key;
} uasset_ftext_table_view;

/** Read a plain tagged TextProperty's exact StringTableEntry history.
 * Modern and legacy tag generations are accepted. Caller supplies a verified
 * tagged range. Other histories and unsupported tag framing are rejected.
 * Out is unchanged on failure. */
UASSET_API uasset_status uasset_package_get_ftext_table(uasset_package* package,
                                                        const uasset_tagged_stream_range* range,
                                                        uint32_t ordinal,
                                                        uasset_ftext_table_value** out,
                                                        uasset_error* error);

/** Inspect an immutable StringTableEntry history; out is unchanged on error. */
UASSET_API uasset_status uasset_ftext_table_get_view(const uasset_ftext_table_value* value,
                                                     uasset_ftext_table_view* out,
                                                     uasset_error* error);

/** Release a value returned by the library. NULL is accepted. */
UASSET_API void uasset_ftext_table_release(uasset_ftext_table_value* value);

/** Replace only the encoded key of an existing supported StringTableEntry
 * history with a same-wire-size FString. The table ID, flags, tag and
 * surrounding bytes are unchanged; no table assets or dependencies are
 * resolved or modified. A failed edit leaves the export unchanged. */
UASSET_API uasset_status uasset_package_set_ftext_table_key(uasset_package* package,
                                                            const uasset_tagged_stream_range* range,
                                                            uint32_t ordinal,
                                                            const uasset_fstring_value* key,
                                                            uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
