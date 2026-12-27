// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_BINARY_PRIMITIVES_H
#define LIBUASSET_ADVANCED_PACKAGE_BINARY_PRIMITIVES_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/package/metadata.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decodes one serialized FEngineVersion value.
 *
 * The wire form is uint16 major, uint16 minor, uint16 patch, uint32 changelist
 * and a branch FString (Specifications/01-Binary-Encoding.md section 6.2).
 * Changelist bit 31 marks a licensee build and is reported in
 * is_licensee_build; changelist keeps the stored 32-bit value and
 * changelist_number masks bit 31 off. Trailing bytes are allowed and reported
 * through out_consumed. All outputs are unchanged on failure; error may be
 * NULL.
 *
 * @param swapped 0 for little-endian, 1 for byte-swapped scalars/strings.
 * @param data Non-NULL wire bytes.
 * @param size Input byte count.
 * @param out_info Non-NULL destination metadata.
 * @param out_branch Non-NULL branch string output, released with
 *        uasset_string_release.
 * @param out_consumed Non-NULL output receiving consumed wire bytes.
 * @param error Optional error output.
 * @return UASSET_OK or an argument/malformed-structure error.
 */
UASSET_API uasset_status uasset_engine_version_decode(uint8_t swapped, const uint8_t* data,
                                                      size_t size,
                                                      uasset_engine_version_info* out_info,
                                                      uasset_string* out_branch,
                                                      size_t* out_consumed, uasset_error* error);

/**
 * Decodes one packed unsigned integer accepted by the 32-bit reader.
 *
 * Groups are least-significant first with the continuation flag in bit 0 and
 * seven payload bits in bits 1-7 (Specifications/01-Binary-Encoding.md section
 * 3.2). Up to 10 bytes are accepted for legacy widened 32-bit values, matching
 * BinaryReader::read_packed_u32; encodings beyond 10 bytes, 64-bit overflow
 * and decoded values above UINT32_MAX are rejected. Trailing bytes are allowed
 * and reported through out_consumed. Outputs are unchanged on failure; error
 * may be NULL.
 *
 * @param data Non-NULL wire bytes.
 * @param size Input byte count.
 * @param out_value Non-NULL decoded value output.
 * @param out_consumed Non-NULL output receiving consumed wire bytes.
 * @param error Optional error output.
 * @return UASSET_OK or an argument/malformed-structure error.
 */
UASSET_API uasset_status uasset_packed_u32_decode(const uint8_t* data, size_t size,
                                                  uint32_t* out_value, size_t* out_consumed,
                                                  uasset_error* error);

/**
 * Decodes one packed unsigned integer accepted by the 64-bit reader.
 *
 * Uses the same base-128 layout as uasset_packed_u32_decode, accepts at most 10
 * bytes and rejects continuation bytes beyond that limit or values overflowing
 * 64 bits. Trailing bytes are allowed and reported through out_consumed.
 * Outputs are unchanged on failure; error may be NULL.
 *
 * @param data Non-NULL wire bytes.
 * @param size Input byte count.
 * @param out_value Non-NULL decoded value output.
 * @param out_consumed Non-NULL output receiving consumed wire bytes.
 * @param error Optional error output.
 * @return UASSET_OK or an argument/malformed-structure error.
 */
UASSET_API uasset_status uasset_packed_u64_decode(const uint8_t* data, size_t size,
                                                  uint64_t* out_value, size_t* out_consumed,
                                                  uasset_error* error);

/** Legacy custom-version container wire formats. */
typedef enum uasset_custom_version_wire_format {
    /** LegacyFileVersion -1: custom-version container is absent. */
    UASSET_CUSTOM_VERSION_WIRE_NONE = 0,
    /** LegacyFileVersion -2: uint32 tag plus int32 version entries. */
    UASSET_CUSTOM_VERSION_WIRE_ENUM_TAG = 1,
    /** LegacyFileVersion -5..-3: GUID plus int32 version plus friendly FString. */
    UASSET_CUSTOM_VERSION_WIRE_GUID_FRIENDLY = 2,
    /** LegacyFileVersion -9..-6: GUID plus int32 version entries. */
    UASSET_CUSTOM_VERSION_WIRE_OPTIMIZED = 3
} uasset_custom_version_wire_format;

/**
 * Version-gated primitive and summary/table layout flags.
 *
 * Presence flags reflect the decoded summary layout for the package's stored
 * LegacyFileVersion and version values; they are read-only observations and
 * do not change the package. exports_use_64bit_sizes reports the documented
 * UE4 >= 511 export SerialSize/SerialOffset width gate. Invalid legacy format
 * generations are rejected rather than mapped to an inferred layout.
 */
typedef struct uasset_package_version_layout {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored legacy file format generation selector. */
    int32_t legacy_file_version;
    /** Nonzero when the summary carries LegacyUE3Version (Legacy != -4). */
    uint8_t has_legacy_ue3_version_field;
    /** Nonzero when FileVersionUE5 was serialized (Legacy <= -8). */
    uint8_t has_file_version_ue5_field;
    /** Nonzero when the 20-byte SavedHash field replaced the legacy Guid. */
    uint8_t has_saved_hash_field;
    /** Nonzero when the legacy 16-byte package GUID field is present. */
    uint8_t has_legacy_package_guid_field;
    /** Nonzero when PersistentGuid is serialized. */
    uint8_t has_persistent_package_guid_field;
    /** Nonzero when OwnerPersistentGuid is serialized. */
    uint8_t has_owner_persistent_package_guid_field;
    /** Nonzero when full SavedByEngineVersion is serialized. */
    uint8_t has_saved_by_engine_version_field;
    /** Nonzero when full CompatibleWithEngineVersion is serialized. */
    uint8_t has_compatible_with_engine_version_field;
    /** Nonzero when the legacy int32 EngineChangelist field is serialized. */
    uint8_t has_legacy_engine_changelist_field;
    /** Nonzero when export SerialSize/SerialOffset use 64-bit fields. */
    uint8_t exports_use_64bit_sizes;
    /** uasset_custom_version_wire_format value selected by LegacyFileVersion. */
    uint8_t custom_version_wire_format;
    /** Reserved padding; zero. */
    uint8_t reserved;
} uasset_package_version_layout;

/**
 * Copies version-gated primitive and summary/table layout flags.
 *
 * Flags are derived only from the package's stored summary versions and
 * presence flags, following the version thresholds listed in
 * Specifications/01-Binary-Encoding.md, 03-Package-Summary.md and
 * 04-Versioning.md. Output remains unchanged on failure; error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param out Non-NULL destination layout metadata.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL arguments, or
 *         UASSET_ERROR_UNSUPPORTED_VERSION for an invalid stored legacy version.
 */
UASSET_API uasset_status uasset_package_get_version_layout(const uasset_package* package,
                                                           uasset_package_version_layout* out,
                                                           uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_BINARY_PRIMITIVES_H */
