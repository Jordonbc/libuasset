#ifndef LIBUASSET_FTEXT_H
#define LIBUASSET_FTEXT_H

#include "libuasset.h"
#include "libuasset_values.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Tri-state layout gate values supplied to FText decoders.
 *
 * ZERO (auto) resolves a gate only where specified data unambiguously determines
 * the layout and otherwise returns LU_ERROR_SCHEMA_UNRESOLVED. ONE selects the
 * absent layout; TWO selects the present layout. Public callers use 1 or 2 for
 * gates whose specification ordinal is not enumerated.
 */
#define LU_FTEXT_GATE_AUTO 0U
#define LU_FTEXT_GATE_ABSENT 1U
#define LU_FTEXT_GATE_PRESENT 2U

/**
 * Caller callback decoding one NamedFormat argument-key string whose exact
 * string class is unresolved by specification U-001.
 *
 * The callback receives the remaining bytes at the key position and must set
 * consumed to the exact positive number of bytes read (at most available_size)
 * and out_key_text to an owned NUL-terminated UTF-8 string allocated with
 * malloc-compatible storage. On success the library adopts out_key_text and
 * releases it with lu_string_release; on error out_key_text, if set, is also
 * released by the library. The callback must not throw. error may be NULL.
 */
typedef lu_status (*lu_ftext_named_format_key_decoder)(void* user_data, const uint8_t* data,
                                                       size_t available_size, size_t* consumed,
                                                       lu_string* out_key_text, lu_error* error);

/** Caller-supplied NamedFormat argument-key schema hook. */
typedef struct lu_ftext_named_format_hook {
    /** Size of this structure in bytes, set by the caller (0 or sizeof). */
    uint32_t struct_size;
    /** Opaque caller pointer passed unchanged to decode; lifetime caller-owned. */
    void* user_data;
    /** Required callback when this hook is supplied. */
    lu_ftext_named_format_key_decoder decode;
} lu_ftext_named_format_hook;

/**
 * Caller-supplied FText layout gates for external-schema resolution.
 *
 * Gates not relevant to the selected history or argument type are ignored.
 * struct_size must be 0 or at least sizeof(lu_ftext_decode_gates); zeroed
 * fields mean auto. Valid values are 0..2.
 */
typedef struct lu_ftext_decode_gates {
    /** Size of this structure in bytes, set by the caller. */
    uint32_t struct_size;
    /** Pre-FTEXT_HISTORY top-level Namespace/Key presence (pre-368 only). */
    uint8_t legacy_namespace_key;
    /** ArgumentFormat/FormatArgumentData ArgumentName is FString (1) or FText (2).
     * The specification names VER_UE4_K2NODE_VAR_REFERENCEGUIDS without
     * enumerating its ordinal, so auto returns LU_ERROR_SCHEMA_UNRESOLVED. */
    uint8_t argument_name_is_fstring;
    /** FFormatArgumentData Type byte is serialized (absent assumes Text). The
     * specification names FEditorObjectVersion::TextFormatArgumentDataIsVariant
     * without enumerating its ordinal, so auto returns LU_ERROR_SCHEMA_UNRESOLVED. */
    uint8_t argument_data_has_variant_type;
    /** FFormatArgumentData Int width: absent = 32-bit, present = 64-bit.
     * Specification 12.3 section 1.5 gives the gate value
     * FUE5ReleaseStreamObjectVersion::TextFormatArgumentData64bitSupport (12),
     * but the custom-version GUID is not enumerated in the specifications, so
     * auto returns SCHEMA_UNRESOLVED for Int arguments. */
    uint8_t argument_data_int64_support;
    /** FNumberFormattingOptions AlwaysSign bool is serialized. The
     * specification names FEditorObjectVersion::AddedAlwaysSignNumberFormattingOption
     * without enumerating its ordinal, so auto returns LU_ERROR_SCHEMA_UNRESOLVED. */
    uint8_t options_always_sign;
    /** AsCurrency stores a leading CurrencyCode FString. The specification names
     * VER_UE4_ADDED_CURRENCY_CODE_TO_FTEXT without enumerating its ordinal, so
     * auto returns LU_ERROR_SCHEMA_UNRESOLVED. */
    uint8_t currency_code_present;
    /** FFormatArgumentData UInt width: absent = 32-bit, present = 64-bit.
     * Specification 12.3 section 1.5 omits a UInt width row, so auto always
     * returns SCHEMA_UNRESOLVED and callers must select the layout explicitly. */
    uint8_t argument_data_uint64_support;
    /** Reserved padding; must be zero. */
    uint8_t reserved[7];
    /** Optional NamedFormat key codec hook; NULL leaves U-001 unresolved. */
    const lu_ftext_named_format_hook* named_format_hook;
} lu_ftext_decode_gates;

/**
 * Decode one standalone FText record from a bounded buffer into a value
 * snapshot.
 *
 * The package supplies stored versions, byte order, names and reference
 * tables. gates may be NULL (all auto); for pre-FTEXT_HISTORY packages the
 * caller must explicitly supply legacy_namespace_key because the namespace/
 * key gate ordinal is not enumerated. gates->named_format_hook may be NULL;
 * without it NamedFormat count>0 returns LU_ERROR_SCHEMA_UNRESOLVED (U-001),
 * while provided it decodes argument keys and pairs. Decoding consumes exactly
 * one FText record and reports its encoded size in consumed without requiring
 * the input to end there. Nested FText values inherit the same gates and hook.
 * Unknown histories, unresolved gates and unsupported arguments return
 * LU_ERROR_SCHEMA_UNRESOLVED. On success release the snapshot with
 * lu_property_value_release; outputs are unchanged on error.
 */
LU_API lu_status lu_package_decode_ftext_value(const lu_package* package, const uint8_t* data,
                                               size_t size, const lu_ftext_decode_gates* gates,
                                               lu_property_value** out_value, size_t* consumed,
                                               lu_error* error);

/**
 * Read one plain tagged TextProperty by ordinal from a caller-verified stream
 * and decode it with the supplied gates/hook. Modern and legacy tag
 * generations are accepted. The resulting snapshot is relative to the
 * property value region and carries the property name. On error out_value is
 * unchanged. error may be NULL.
 */
LU_API lu_status lu_package_get_ftext_property_value(
    lu_package* package, const lu_tagged_stream_range* range, uint32_t ordinal,
    const lu_ftext_decode_gates* gates, lu_property_value** out_value, lu_error* error);

/** Decode one standalone FFormatArgumentValue into a snapshot. */
LU_API lu_status lu_package_decode_ftext_argument_value(const lu_package* package,
                                                        const uint8_t* data, size_t size,
                                                        const lu_ftext_decode_gates* gates,
                                                        lu_property_value** out_value,
                                                        size_t* consumed, lu_error* error);

/**
 * Decode one standalone FFormatArgumentData into a snapshot.
 *
 * The gates argument_name_is_fstring, argument_data_has_variant_type,
 * argument_data_int64_support and argument_data_uint64_support select the
 * layout when stored versions cannot prove it. Gates whose specification
 * ordinal is not enumerated must be supplied explicitly; auto returns
 * LU_ERROR_SCHEMA_UNRESOLVED rather than guessing. consumed reports bytes read.
 */
LU_API lu_status lu_package_decode_ftext_argument_data(const lu_package* package,
                                                       const uint8_t* data, size_t size,
                                                       const lu_ftext_decode_gates* gates,
                                                       lu_property_value** out_value,
                                                       size_t* consumed, lu_error* error);

/** ETextFlag bits from specification 12.3 section 1.2. */
enum lu_ftext_flag {
    LU_FTEXT_FLAG_TRANSIENT = 0x01U,
    LU_FTEXT_FLAG_CULTURE_INVARIANT = 0x02U,
    LU_FTEXT_FLAG_CONVERTED_PROPERTY = 0x04U,
    LU_FTEXT_FLAG_IMMUTABLE = 0x08U,
    LU_FTEXT_FLAG_INITIALIZED_FROM_STRING = 0x10U
};

/** All defined ETextFlag bits. */
#define LU_FTEXT_FLAG_KNOWN_MASK 0x1fU

/** Save-only flags masked to zero in persistent archives. */
#define LU_FTEXT_FLAG_SAVE_ONLY_MASK                                                               \
    (LU_FTEXT_FLAG_CONVERTED_PROPERTY | LU_FTEXT_FLAG_INITIALIZED_FROM_STRING)

/** ETextHistoryType stored in the top-level FText byte (-1 is None). */
enum lu_ftext_history_type {
    LU_FTEXT_HISTORY_NONE = -1,
    LU_FTEXT_HISTORY_BASE = 0,
    LU_FTEXT_HISTORY_NAMED_FORMAT = 1,
    LU_FTEXT_HISTORY_ORDERED_FORMAT = 2,
    LU_FTEXT_HISTORY_ARGUMENT_FORMAT = 3,
    LU_FTEXT_HISTORY_AS_NUMBER = 4,
    LU_FTEXT_HISTORY_AS_PERCENT = 5,
    LU_FTEXT_HISTORY_AS_CURRENCY = 6,
    LU_FTEXT_HISTORY_AS_DATE = 7,
    LU_FTEXT_HISTORY_AS_TIME = 8,
    LU_FTEXT_HISTORY_AS_DATE_TIME = 9,
    LU_FTEXT_HISTORY_TRANSFORM = 10,
    LU_FTEXT_HISTORY_STRING_TABLE_ENTRY = 11,
    LU_FTEXT_HISTORY_TEXT_GENERATOR = 12
};

/**
 * Apply documented persistent-save flag masking to stored FText flags.
 *
 * ConvertedProperty and InitializedFromString are masked to zero in a
 * persistent archive and restored in memory after save. Stored flags with
 * undefined bits are rejected as malformed; out_masked is unchanged on
 * error. error may be NULL.
 */
LU_API lu_status lu_ftext_mask_save_only_flags(uint32_t stored_flags, uint32_t* out_masked,
                                               lu_error* error);

/**
 * Decoded FNumberFormattingOptions record.
 *
 * The AlwaysSign field is present only when the stored
 * FEditorObjectVersion is at least AddedAlwaysSignNumberFormattingOption.
 * The specification does not enumerate that numeric gate (U-009), so the
 * caller supplies whether the field is serialized; the library never
 * guesses it from unrelated versions.
 */
typedef struct lu_number_formatting_options {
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
} lu_number_formatting_options;

/**
 * Decode one FNumberFormattingOptions record from a bounded buffer.
 *
 * The record uses the package byte order. Both archive bools must be
 * exactly 0 or 1 and the rounding mode must be in 0..6. Trailing bytes are
 * allowed because the record may be embedded in an FText history; consumed
 * receives the exact number of bytes read. On error out is unchanged.
 * error may be NULL.
 */
LU_API lu_status lu_ftext_decode_number_formatting_options(const lu_package* package,
                                                           const uint8_t* data, size_t size,
                                                           uint8_t always_sign_serialized,
                                                           lu_number_formatting_options* out,
                                                           size_t* consumed, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
