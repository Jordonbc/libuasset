#ifndef LIBUASSET_ADVANCED_PACKAGE_ASSET_PRESERVATION_H
#define LIBUASSET_ADVANCED_PACKAGE_ASSET_PRESERVATION_H

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Owned read-side preservation report for one asset export. */
typedef struct uasset_asset_preservation_report uasset_asset_preservation_report;

/** Summary flags for cross-cutting asset preservation evidence. */
typedef enum uasset_asset_preservation_flag {
    /** Stored custom-version entries were copied and remain available. */
    UASSET_ASSET_PRESERVATION_FLAG_CUSTOM_VERSIONS_PRESERVED = 1U << 0,
    /** Exact export payload bytes were copied into the report. */
    UASSET_ASSET_PRESERVATION_FLAG_EXPORT_PAYLOAD_PRESERVED = 1U << 1,
    /** Exact top-level tagged stream bytes are available. */
    UASSET_ASSET_PRESERVATION_FLAG_TAGGED_STREAM_PRESERVED = 1U << 2,
    /** At least one stored tag carries unknown flag bits. */
    UASSET_ASSET_PRESERVATION_FLAG_UNKNOWN_TAG_FLAGS_PRESENT = 1U << 3,
    /** At least one stored tag carries an extension block. */
    UASSET_ASSET_PRESERVATION_FLAG_TAG_EXTENSIONS_PRESENT = 1U << 4,
    /** At least one stored tag records skipped serialization. */
    UASSET_ASSET_PRESERVATION_FLAG_SKIPPED_TAGS_PRESENT = 1U << 5,
    /** Asset inspection identified an opaque native block. */
    UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_NATIVE_BLOCK_PRESENT = 1U << 6,
    /** The opaque native block is cooked-only scope. */
    UASSET_ASSET_PRESERVATION_FLAG_OPAQUE_COOKED_ONLY = 1U << 7,
    /** Uncooked-scope validation rejected the inspected export as cooked. */
    UASSET_ASSET_PRESERVATION_FLAG_COOKED_REJECTED = 1U << 8,
    /** Export order, outer/class/super indices and references were copied exactly. */
    UASSET_ASSET_PRESERVATION_FLAG_SUBOBJECT_ORDERING_PRESERVED = 1U << 9,
    /** Raw summary metadata count/offset fields were copied without normalization. */
    UASSET_ASSET_PRESERVATION_FLAG_METADATA_FIELDS_PRESERVED = 1U << 10,
    /** At least one metadata/thumbnail/registry/tile section offset was present. */
    UASSET_ASSET_PRESERVATION_FLAG_METADATA_SECTIONS_PRESENT = 1U << 11,
    /** The stored export payload is byte-swapped. */
    UASSET_ASSET_PRESERVATION_FLAG_BYTE_SWAPPED = 1U << 12,
    /** Asset inspection decoded stored strip-data flags. */
    UASSET_ASSET_PRESERVATION_FLAG_STRIP_FLAGS_PRESENT = 1U << 13,
    /** Material inspection decoded length-delimited shader-map blocks. */
    UASSET_ASSET_PRESERVATION_FLAG_SHADER_MAP_BLOCKS_PRESENT = 1U << 14,
    /** Asset inspection identified the DataTable custom Data section. */
    UASSET_ASSET_PRESERVATION_FLAG_DATA_TABLE_SECTION_PRESENT = 1U << 15,
    /** Animation inspection decoded bSerializeCompressedData. */
    UASSET_ASSET_PRESERVATION_FLAG_ANIM_COMPRESSED_FLAG_PRESENT = 1U << 16,
    /** Sound inspection decoded the stored USoundWave Flags word. */
    UASSET_ASSET_PRESERVATION_FLAG_SOUND_WAVE_FLAGS_PRESENT = 1U << 17
} uasset_asset_preservation_flag;

/** Summary of one asset preservation inspection. */
typedef struct uasset_asset_preservation_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_asset_preservation_flag bitmask. */
    uint32_t flags;
    /** Selected export table index. */
    uint32_t export_index;
    /** Asset family from asset inspection. */
    uint32_t asset_family;
    /** Number of copied custom-version entries. */
    uint32_t custom_version_count;
    /** Number of top-level tagged properties when the frame was discovered. */
    uint32_t tagged_property_count;
    /** Number of tags carrying unknown flag bits. */
    uint32_t unknown_flag_tag_count;
    /** Number of tags carrying extension blocks. */
    uint32_t extension_tag_count;
    /** Number of tags recording skipped serialization. */
    uint32_t skipped_tag_count;
    /** uasset_status from uncooked-scope validation of the asset inspection. */
    uint32_t cooked_validation_status;
    /** Stored package flags. */
    uint32_t package_flags;
    /** Package flags after transient masking. */
    uint32_t effective_package_flags;
    /** Legacy file version value. */
    int32_t legacy_file_version;
    /** UE4 object version value. */
    int32_t file_version_ue4;
    /** UE5 object version value. */
    int32_t file_version_ue5;
    /** Licensee version value. */
    int32_t file_version_licensee;
    /** Stored outer package index. */
    int32_t outer_index;
    /** Stored class package index. */
    int32_t class_index;
    /** Stored super package index. */
    int32_t super_index;
    /** Stored template package index. */
    int32_t template_index;
    /** uasset_reference_kind classification of outer_index. */
    uint32_t outer_reference_kind;
    /** uasset_reference_kind classification of class_index. */
    uint32_t class_reference_kind;
    /** uasset_reference_kind classification of super_index. */
    uint32_t super_reference_kind;
    /** Export SerialOffset. */
    int64_t serial_offset;
    /** Export SerialSize. */
    int64_t serial_size;
    /** Exact copied export payload byte count. */
    uint64_t payload_size;
    /** Export payload offset of the tagged stream when has_property_frame is nonzero. */
    uint64_t tagged_stream_offset;
    /** Tagged stream byte count including None terminator when framed. */
    uint64_t tagged_stream_length;
    /** Export payload offset of the opaque native block when present. */
    uint64_t opaque_native_offset;
    /** Opaque native block byte count when present. */
    uint64_t opaque_native_size;
    /** Nonzero when the export reflected property frame was discovered. */
    uint8_t has_property_frame;
    /** Nonzero when asset inspection identified an opaque native block. */
    uint8_t has_opaque_native_block;
    /** Nonzero when asset inspection decoded a cooked indicator. */
    uint8_t has_cooked_flag;
    /** Decoded cooked indicator when has_cooked_flag is nonzero. */
    uint8_t is_cooked;
    /** Nonzero when the package uses byte-swapped encoding. */
    uint8_t byte_swapped;
    /** Nonzero when summary metadata reports at least one metadata-bearing section. */
    uint8_t has_metadata_sections;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_asset_preservation_info;

/**
 * Inspects one asset export and produces a read-only preservation report.
 *
 * The report integrates existing summary, custom-version, export-table, tagged
 * property, asset-classification and asset-inspection views without mutating
 * the package. It copies the exact export payload bytes and copies every
 * stored custom-version key/value entry. Exact tagged-stream and opaque native
 * spans are exposed as slices of the retained payload, so unknown flag bits,
 * extension blocks, skipped properties, opaque native data and editor bulk
 * record bytes remain byte-for-byte available for callers using the existing
 * low-level codecs (for example `uasset_editor_bulk_data_decode`).
 *
 * Export order and stored outer/class/super/template indices are reported with
 * package-reference classifications; the report never rewrites or reorders
 * subobjects. Summary metadata counts/offsets are copied raw, including any
 * stale or regenerated asset-metadata section positions, and are not
 * normalized. Uncooked-scope validation is probed with the existing asset
 * inspection rules and records UASSET_ERROR_UNSUPPORTED_COOKED without changing
 * the retained payload.
 *
 * On success *out_report owns the report and must be released with
 * uasset_asset_preservation_report_release. On failure *out_report is unchanged.
 * error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index.
 * @param out_report Non-NULL report output; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/structure/inspection error.
 */
UASSET_API uasset_status uasset_package_inspect_asset_preservation(const uasset_package* package,
                                                       uint32_t export_index,
                                                       uasset_asset_preservation_report** out_report,
                                                       uasset_error* error);

/** Copies the preservation summary. out is unchanged on error. */
UASSET_API uasset_status uasset_asset_preservation_get_info(const uasset_asset_preservation_report* report,
                                                uasset_asset_preservation_info* out, uasset_error* error);

/** Copies the raw package summary metadata captured for the report. */
UASSET_API uasset_status uasset_asset_preservation_get_summary_metadata(
    const uasset_asset_preservation_report* report, uasset_package_summary_metadata* out, uasset_error* error);

/** Copies the existing asset export inspection snapshot used by the report. */
UASSET_API uasset_status uasset_asset_preservation_get_asset_inspection(
    const uasset_asset_preservation_report* report, uasset_asset_export_inspection* out, uasset_error* error);

/**
 * Borrows the exact retained export payload bytes.
 *
 * The pointer is valid until report release. Outputs are unchanged on invalid
 * arguments.
 */
UASSET_API uasset_status uasset_asset_preservation_get_export_payload(
    const uasset_asset_preservation_report* report, const uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Borrows the exact retained top-level tagged stream bytes.
 *
 * Returns UNSUPPORTED_OPERATION when the export was not framed. The pointer is
 * valid until report release; outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_asset_preservation_get_tagged_stream(const uasset_asset_preservation_report* report,
                                                         const uint8_t** out_data, size_t* out_size,
                                                         uasset_error* error);

/**
 * Borrows the exact retained opaque native block bytes.
 *
 * Returns UNSUPPORTED_OPERATION when inspection reported no opaque block. The
 * pointer is valid until report release; outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_asset_preservation_get_opaque_native(const uasset_asset_preservation_report* report,
                                                         const uint8_t** out_data, size_t* out_size,
                                                         uasset_error* error);

/** Returns the number of copied custom-version entries, or 0 for NULL. */
UASSET_API uint32_t
uasset_asset_preservation_custom_version_count(const uasset_asset_preservation_report* report);

/**
 * Copies one retained custom-version entry and its key/friendly/registered names.
 *
 * Strings are returned through optional uasset_string outputs and released with
 * uasset_string_release. Outputs remain unchanged on error.
 */
UASSET_API uasset_status uasset_asset_preservation_get_custom_version(
    const uasset_asset_preservation_report* report, uint32_t index, uasset_custom_version_info* out_info,
    uasset_string* out_key, uasset_string* out_friendly_name, uasset_string* out_registered_name,
    uasset_error* error);

/** Releases a preservation report. NULL is accepted. */
UASSET_API void uasset_asset_preservation_report_release(uasset_asset_preservation_report* report);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_ASSET_PRESERVATION_H */
