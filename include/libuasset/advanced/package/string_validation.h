// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_STRING_VALIDATION_H
#define LIBUASSET_ADVANCED_PACKAGE_STRING_VALIDATION_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Validated serialized string wire form. */
typedef enum uasset_string_wire_kind {
    /** Standard FString canonical empty form: int32 N == 0, no payload. */
    UASSET_STRING_WIRE_FSTRING_EMPTY = 0,
    /** Standard FString ANSI form: int32 N > 0 including final NUL byte. */
    UASSET_STRING_WIRE_FSTRING_ANSI = 1,
    /** Standard FString UTF-16 form: int32 N < 0 units including final 0x0000. */
    UASSET_STRING_WIRE_FSTRING_UTF16 = 2,
    /** FUtf8String: int32 byte count N >= 0 followed by N UTF-8 bytes. */
    UASSET_STRING_WIRE_UTF8 = 3
} uasset_string_wire_kind;

/**
 * Validated wire framing, raw retention and Unicode scan metadata.
 *
 * Offsets are relative to the caller's input start. The input bytes are never
 * modified or normalized. Terminator offsets describe the mandatory final
 * ANSI NUL byte or UTF-16 0x0000 code unit. Legacy single-NUL empty strings
 * (N == 1 or N == -1) retain their terminator and are distinct from the
 * canonical N == 0 form. UTF-16 metadata counts and scans only raw code units
 * before any legacy U+FFFF stop unit; retained units after U+FFFF remain part
 * of the validated wire payload but are not part of decoded scan counts.
 */
typedef struct uasset_string_wire_validation_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_string_wire_kind value. */
    uint32_t kind;
    /** Stored signed int32 count prefix. */
    int32_t declared_count;
    /** Nonzero when the validated form carries its final wire terminator. */
    uint8_t has_terminator;
    /** Nonzero for legacy N == 1 ANSI or N == -1 UTF-16 empty forms. */
    uint8_t is_legacy_empty;
    /** Nonzero for UTF-16 FString storage. */
    uint8_t is_utf16;
    /** Nonzero when a legacy U+FFFF stop unit occurs in UTF-16 payload. */
    uint8_t has_utf16_stop_unit;
    /** Nonzero when an unpaired high or low surrogate occurs before any stop. */
    uint8_t has_unpaired_surrogates;
    /** Nonzero when FUtf8String bytes passed strict UTF-8 validation. */
    uint8_t utf8_valid;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Total wire bytes consumed by this one validated value. */
    uint64_t wire_size;
    /** Offset of the payload immediately after the int32 count prefix (4). */
    uint64_t payload_offset;
    /** Payload byte count: N for ANSI/FUtf8, |N|*2 for UTF-16, 0 for N=0. */
    uint64_t payload_size;
    /** Wire offset of the mandatory terminator when has_terminator is nonzero. */
    uint64_t terminator_offset;
    /** Stored raw payload units excluding the mandatory terminator, if any. */
    uint64_t raw_unit_count;
    /** UTF-16 code-unit index of the first U+FFFF stop unit (0 when absent). */
    uint64_t utf16_stop_unit_index;
    /** UTF-16 units scanned before a U+FFFF stop or payload end. */
    uint64_t utf16_decoded_unit_count;
    /** Retained UTF-16 raw units following a U+FFFF stop (0 when absent). */
    uint64_t utf16_units_after_stop;
    /** Valid surrogate pairs before any U+FFFF stop (or UTF-8 astral code points). */
    uint64_t surrogate_pair_count;
    /** Unpaired high surrogates before any U+FFFF stop. */
    uint64_t unpaired_high_surrogate_count;
    /** Unpaired low surrogates before any U+FFFF stop. */
    uint64_t unpaired_low_surrogate_count;
    /** Valid UTF-8 scalar code points for FUtf8String (0 for FString forms). */
    uint64_t utf8_code_point_count;
} uasset_string_wire_validation_info;

/**
 * Validates one standard FString wire value and reports raw retention metadata.
 *
 * Validates signed count framing, configured/default payload bounds, remaining
 * input bounds, INT32_MIN rejection, mandatory ANSI NUL/UTF-16 0x0000
 * terminators, canonical and legacy empty forms, and the legacy U+FFFF stop
 * behavior. UTF-16 surrogate units are accepted raw; paired and unpaired counts
 * are reported without normalizing the input. Trailing bytes after the first
 * valid value are permitted and reported through out_consumed. On failure out
 * and out_consumed remain unchanged.
 *
 * @param swapped 0 for little-endian, 1 for byte-swapped scalar counts/units.
 * @param data Input bytes, non-NULL.
 * @param size Input byte count.
 * @param max_payload_units Maximum raw payload units excluding terminators; 0 uses default limits.
 * @param out Required validation metadata output.
 * @param out_consumed Required output receiving exact consumed wire bytes.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed-structure error.
 */
UASSET_API uasset_status uasset_fstring_validate_wire(uint8_t swapped, const uint8_t* data,
                                                      size_t size, uint64_t max_payload_units,
                                                      uasset_string_wire_validation_info* out,
                                                      size_t* out_consumed, uasset_error* error);

/**
 * Validates one FUtf8String compact wire value and reports raw retention metadata.
 *
 * Reads a nonnegative int32 byte count followed by exactly that many bytes with
 * no terminator. Negative counts (including INT32_MIN), truncation and
 * configured/default bound violations fail. Bytes are validated as strict
 * UTF-8 without changing the raw wire bytes; code-point and astral surrogate
 * pair counts are reported. Trailing bytes after the first valid value are
 * permitted and reported through out_consumed. On failure out and out_consumed
 * remain unchanged.
 *
 * @param swapped 0 for little-endian, 1 for byte-swapped count prefix.
 * @param data Input bytes, non-NULL.
 * @param size Input byte count.
 * @param max_payload_units Maximum payload byte count; 0 uses default limits.
 * @param out Required validation metadata output.
 * @param out_consumed Required output receiving exact consumed wire bytes.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed-structure error.
 */
UASSET_API uasset_status uasset_utf8_string_validate_wire(uint8_t swapped, const uint8_t* data,
                                                          size_t size, uint64_t max_payload_units,
                                                          uasset_string_wire_validation_info* out,
                                                          size_t* out_consumed,
                                                          uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_STRING_VALIDATION_H */
