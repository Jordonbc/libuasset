// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_STRIP_DATA_FLAGS_H
#define LIBUASSET_ADVANCED_PACKAGE_STRIP_DATA_FLAGS_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/* FStripDataFlags global byte bits (unrecognized bits are preserved raw). */
#define UASSET_STRIP_GLOBAL_FLAG_EDITOR_ONLY 0x01U
#define UASSET_STRIP_GLOBAL_FLAG_AUDIO_VISUAL 0x02U
#define UASSET_STRIP_GLOBAL_FLAG_NEEDED_FOR_COOKING 0x04U

/**
 * Decoded two-byte FStripDataFlags prefix.
 *
 * Both stored bytes are raw and never normalized or masked; unknown bits are
 * preserved in the corresponding bytes. The documented GlobalStripFlags bits
 * are also classified into semantic fields. ClassStripFlags has no documented
 * bit assignments here and remains exposed only as the exact stored byte.
 */
typedef struct uasset_strip_data_flags {
    /** Size of this structure in bytes, set by the decoder. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte. */
    uint8_t class_strip_flags;
    /** Nonzero when GlobalStripFlags bit 0 (EditorOnly) is set. */
    uint8_t editor_only_strip_flag;
    /** Nonzero when GlobalStripFlags bit 1 (AudioVisual) is set. */
    uint8_t audio_visual_strip_flag;
    /** Nonzero when GlobalStripFlags bit 2 (NeededForCooking) is set. */
    uint8_t needed_for_cooking_strip_flag;
    /** GlobalStripFlags bits outside the documented low three bits, raw. */
    uint8_t unknown_global_bits;
    /** Nonzero when unknown_global_bits is nonzero. */
    uint8_t has_unknown_global_bits;
    /** Reserved padding; zero. */
    uint8_t reserved;
} uasset_strip_data_flags;

/**
 * Decodes the two-byte FStripDataFlags prefix.
 *
 * The caller establishes that archive-version compatibility requires or omits
 * the prefix; when present, this function reads exactly two bytes and leaves
 * the stored values untouched. Trailing bytes after the prefix are permitted.
 * On failure out and out_consumed are unchanged. error may be NULL.
 *
 * @param data Input bytes; must be non-NULL and contain at least two bytes.
 * @param size Input byte count.
 * @param out Required destination receiving the decoded flags.
 * @param out_consumed Optional destination receiving the consumed 2-byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL arguments or
 *         UASSET_ERROR_MALFORMED_PROPERTY when fewer than two bytes are supplied.
 */
UASSET_API uasset_status uasset_strip_data_flags_decode(const uint8_t* data, size_t size,
                                                        uasset_strip_data_flags* out,
                                                        size_t* out_consumed, uasset_error* error);

/**
 * Encodes the exact two-byte FStripDataFlags prefix into caller storage.
 *
 * Stores the supplied GlobalStripFlags and ClassStripFlags bytes verbatim,
 * including unknown global bits and nonzero class flags, without normalization.
 * out must have exactly two bytes; it is unchanged on error. error may be NULL.
 *
 * @param global_strip_flags Stored GlobalStripFlags byte.
 * @param class_strip_flags Stored ClassStripFlags byte.
 * @param out Destination buffer of exactly two bytes.
 * @param size Destination capacity in bytes; must equal two.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_strip_data_flags_encode(uint8_t global_strip_flags,
                                                        uint8_t class_strip_flags, uint8_t* out,
                                                        size_t size, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_STRIP_DATA_FLAGS_H */
