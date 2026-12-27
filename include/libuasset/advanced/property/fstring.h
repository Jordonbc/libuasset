// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_FSTRING_H
#define LIBUASSET_ADVANCED_PROPERTY_FSTRING_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum uasset_fstring_form {
    /** Canonical empty string: int32 zero, no terminator follows. */
    UASSET_FSTRING_EMPTY = 0,
    /** ANSI bytes as stored, not assumed to be UTF-8. */
    UASSET_FSTRING_ANSI = 1,
    /** Raw unsigned UTF-16 code units, not normalized or decoded. */
    UASSET_FSTRING_UTF16 = 2
} uasset_fstring_form;

/** A raw value view, excluding the final wire terminator. units counts
 * bytes for ANSI and uint16_t code units for UTF16, in host order. A
 * decoded legacy empty retains form ANSI/UTF16 with zero units, distinct
 * from the canonical EMPTY form. */
typedef struct uasset_fstring_view {
    uint32_t form;
    size_t units;
    const uint8_t* ansi;
    const uint16_t* utf16;
} uasset_fstring_view;

/** Library-owned immutable raw FString value. */
typedef struct uasset_fstring_value uasset_fstring_value;

/** Copy a raw value. A newly constructed empty string uses the canonical
 * EMPTY form. For a non-empty input, only the pointer matching form is read.
 * Out is unchanged on error. Release success with uasset_fstring_release. */
UASSET_API uasset_status uasset_fstring_create(const uasset_fstring_view* view,
                                               uasset_fstring_value** out, uasset_error* error);

/** Decode exactly one standard FString value. swapped is 0 little endian
 * or 1 big endian. Wire counts, bounds and final terminators are validated.
 * Out is unchanged on error; release success with uasset_fstring_release. */
UASSET_API uasset_status uasset_fstring_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                               uasset_fstring_value** out, uasset_error* error);

/** Borrow read-only raw units until value is released. The view needs no
 * separate release. Out remains unchanged on failure. */
UASSET_API uasset_status uasset_fstring_get_view(const uasset_fstring_value* value,
                                                 uasset_fstring_view* out, uasset_error* error);

/** Encode a complete FString. Read→write preserves ANSI/UTF16 units and
 * legacy empty form. Release out_data with uasset_buffer_release; both
 * outputs remain unchanged on failure. swapped is 0 little or 1 big. */
UASSET_API uasset_status uasset_fstring_encode(const uasset_fstring_value* value, uint8_t swapped,
                                               uint8_t** out_data, size_t* out_size,
                                               uasset_error* error);

/** Encode a complete FString from a raw view using an explicit form.
 * The view must be self-consistent: EMPTY has zero units, ANSI reads ansi and
 * UTF16 reads utf16. A non-empty view encodes with the selected representation;
 * an explicit zero-unit ANSI or UTF16 view encodes the legacy N == 1 / N == -1
 * single-NUL empty form, distinct from the canonical EMPTY form. Unit counts
 * are bounded by the default string limit and int32 length limits. Release
 * out_data with uasset_buffer_release; outputs remain unchanged on failure. */
UASSET_API uasset_status uasset_fstring_encode_view(const uasset_fstring_view* view,
                                                    uint8_t swapped, uint8_t** out_data,
                                                    size_t* out_size, uasset_error* error);

/** Release a value allocated by the library. NULL is accepted. */
UASSET_API void uasset_fstring_release(uasset_fstring_value* value);

/** Read one existing StrProperty by ordinal in a caller-verified stream.
 * Only standard FString layout is supported, not compact UTF8/ANSI string
 * properties or FText. Out remains unchanged on failure. */
UASSET_API uasset_status uasset_package_get_fstring_property(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    uasset_fstring_value** out, uasset_error* error);

/** Replace a validated StrProperty value only if the encoded wire length
 * stays the same. No changes to tag, export layout or other bytes.
 * Save the package with the normal writer. On error the export is unchanged. */
UASSET_API uasset_status uasset_package_set_fstring_property(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_fstring_value* value, uasset_error* error);

/** Explicitly replace a StrProperty with a differently sized FString in an
 * ordinary, fully framed editor UObject export (UE5 >= 1010). The script must
 * start at byte zero and its verified lazy GUID annotation must end at the
 * export boundary. Siblings must be standard fixed numeric fields or exact
 * FStrings. No unknown native bytes or speculative offset relocation are
 * allowed. In a loaded package, save and reopen any pending replacements
 * of other exports before changing size. The tag Size and script end are
 * recomputed, while sibling bytes and the annotation remain unchanged. The
 * ordinary writer preflights the edit in memory; on any error the package is
 * unchanged and no file is written. Rediscover the property range before
 * subsequent reads or writes.
 * The existing same-size setter retains its original contract. */
UASSET_API uasset_status uasset_package_resize_fstring_property(uasset_package* package,
                                                                uint32_t export_index,
                                                                uint32_t ordinal,
                                                                const uasset_fstring_value* value,
                                                                uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
