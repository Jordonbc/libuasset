// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_ALIGNMENT_INSPECTION_H
#define LIBUASSET_ADVANCED_PACKAGE_ALIGNMENT_INSPECTION_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Read-only package layout alignment and padding span inspection.
 *
 * Reported spans cover interpreted header, table, thumbnail payload and export
 * payload ranges already parsed from the original package buffer. Zero-length
 * sections are omitted. Structured binary records have no automatic alignment
 * and raw byte buffers have no implicit padding; the only alignment requirement
 * documented for these spans is the 4-byte start alignment of optional offset
 * table blocks. Both the primary block and overflow blocks carry that
 * requirement.
 *
 * The only derived padding span is the 1-3 byte gap between the parsed summary
 * end and a 4-byte-aligned primary offset table when that gap is exactly the
 * minimal alignment adjustment. Larger gaps are not inferred to be padding and
 * padding byte values are not constrained or validated. Uncooked export
 * payloads, bulk data and table records have no documented general alignment;
 * bulk data exposes only its start anchor because the summary stores no region
 * length. Programmatic packages without source bytes have no source layout to
 * inspect.
 *
 * These queries never modify package bytes or layout. Callers inspecting a
 * loaded package observe the same original bytes before and after a query.
 */
typedef enum uasset_alignment_span_kind {
    /** Parsed package summary bytes. */
    UASSET_ALIGNMENT_SPAN_SUMMARY = 1,
    /** Primary optional offset table block. */
    UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY = 2,
    /** One overflow optional offset table block. */
    UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_OVERFLOW = 3,
    /** Minimal alignment bytes before a 4-byte-aligned primary offset table. */
    UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PADDING = 4,
    /** Serialized name table. */
    UASSET_ALIGNMENT_SPAN_NAME_TABLE = 5,
    /** Serialized soft object path table. */
    UASSET_ALIGNMENT_SPAN_SOFT_OBJECT_PATHS = 6,
    /** Serialized gatherable text section. */
    UASSET_ALIGNMENT_SPAN_GATHERABLE_TEXT = 7,
    /** Serialized package localization metadata section. */
    UASSET_ALIGNMENT_SPAN_METADATA = 8,
    /** Serialized import table. */
    UASSET_ALIGNMENT_SPAN_IMPORT_TABLE = 9,
    /** Serialized export table. */
    UASSET_ALIGNMENT_SPAN_EXPORT_TABLE = 10,
    /** Serialized per-export depends map. */
    UASSET_ALIGNMENT_SPAN_DEPENDS_MAP = 11,
    /** Serialized soft package reference list. */
    UASSET_ALIGNMENT_SPAN_SOFT_PACKAGE_REFERENCES = 12,
    /** Serialized searchable names section. */
    UASSET_ALIGNMENT_SPAN_SEARCHABLE_NAMES = 13,
    /** Serialized import type hierarchy section. */
    UASSET_ALIGNMENT_SPAN_IMPORT_TYPE_HIERARCHIES = 14,
    /** Serialized thumbnail table. */
    UASSET_ALIGNMENT_SPAN_THUMBNAIL_TABLE = 15,
    /** One thumbnail payload range. */
    UASSET_ALIGNMENT_SPAN_THUMBNAIL_PAYLOAD = 16,
    /** Main asset registry section bytes. */
    UASSET_ALIGNMENT_SPAN_ASSET_REGISTRY = 17,
    /** Asset registry dependency data section bytes. */
    UASSET_ALIGNMENT_SPAN_ASSET_REGISTRY_DEPENDENCIES = 18,
    /** Serialized world tile info section. */
    UASSET_ALIGNMENT_SPAN_WORLD_TILE_INFO = 19,
    /** Serialized preload dependency array. */
    UASSET_ALIGNMENT_SPAN_PRELOAD_DEPENDENCIES = 20,
    /** One serialized export payload range. */
    UASSET_ALIGNMENT_SPAN_EXPORT_PAYLOAD = 21
} uasset_alignment_span_kind;

/**
 * Documented alignment requirement for one reported span.
 */
typedef enum uasset_alignment_requirement {
    /** No explicit start alignment is specified for the span. */
    UASSET_ALIGNMENT_REQUIREMENT_NONE = 0,
    /** Span start must be 4-byte aligned (optional offset table blocks). */
    UASSET_ALIGNMENT_REQUIREMENT_4_BYTE = 1
} uasset_alignment_requirement;

/**
 * One reported source layout span and its documented alignment requirement.
 */
typedef struct uasset_alignment_span_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_alignment_span_kind value. */
    uint32_t kind;
    /** uasset_alignment_requirement value. */
    uint32_t requirement;
    /** Nonzero when the span start satisfies requirement; always 1 for none. */
    uint32_t aligned;
    /** Zero-based index within a repeated kind; 0 where not repeated. */
    uint32_t item_index;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Span start byte offset from the start of the original package buffer. */
    uint64_t offset;
    /** Span byte length. */
    uint64_t size;
} uasset_alignment_span_info;

/**
 * Summary of source layout alignment facts for a package.
 */
typedef struct uasset_alignment_report_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the package has a loaded source layout to inspect. */
    uint32_t applicable;
    /** Nonzero when applicable and every required span alignment holds. */
    uint32_t alignment_checks_passed;
    /** Nonzero when an optional offset table is present. */
    uint32_t offset_table_present;
    /** Number of reported primary and overflow offset table blocks. */
    uint32_t offset_table_block_count;
    /** Number of reported minimal alignment padding spans (zero or one). */
    uint32_t alignment_padding_count;
    /** Number of reported nonempty layout spans. */
    uint32_t span_count;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Original package buffer size in bytes, or 0 when not applicable. */
    uint64_t file_size;
    /** Parsed summary end offset from the original buffer start. */
    uint64_t summary_end_offset;
    /** Primary offset table start offset, or 0 when absent/not applicable. */
    uint64_t offset_table_offset;
    /** End offset of the primary offset table, or 0 when absent. */
    uint64_t offset_table_end_offset;
    /** BulkDataStartOffset from the summary; negative when absent or not applicable. */
    int64_t bulk_data_start_offset;
} uasset_alignment_report_info;

/**
 * Returns the number of reported layout spans for a package, or 0 for NULL or
 * a package without a loaded source layout.
 */
UASSET_API uint32_t uasset_package_alignment_span_count(const uasset_package* package);

/**
 * Copies one reported layout span in ascending offset order.
 *
 * Spans with equal offset order by kind and then item_index. The output is
 * unchanged on error.
 *
 * @param package Non-NULL package handle.
 * @param index Zero-based span index.
 * @param out_info Non-NULL output overwritten on success.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL arguments or out-of-range
 *         index, or UASSET_ERROR_INTERNAL on allocation failure.
 */
UASSET_API uasset_status uasset_package_get_alignment_span(const uasset_package* package,
                                                           uint32_t index,
                                                           uasset_alignment_span_info* out_info,
                                                           uasset_error* error);

/**
 * Copies the alignment report for a package.
 *
 * A package without a loaded source layout succeeds with applicable zero,
 * checks passed zero, zero counts and zero offset/size fields. The output is
 * unchanged on error.
 *
 * @param package Non-NULL package handle.
 * @param out_info Non-NULL output overwritten on success.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL arguments, or
 *         UASSET_ERROR_INTERNAL on allocation failure.
 */
UASSET_API uasset_status uasset_package_get_alignment_report(const uasset_package* package,
                                                             uasset_alignment_report_info* out_info,
                                                             uasset_error* error);

/**
 * Validates documented alignment requirements for a source layout.
 *
 * Checks every reported span whose requirement is 4-byte alignment. Packages
 * without a loaded source layout have no applicable checks and succeed.
 * Unknown or unspecified gaps and padding byte values are not guessed or
 * rejected; only documented required alignment is enforced.
 *
 * @param package Non-NULL package handle.
 * @param error Optional error output.
 * @return UASSET_OK when valid, UASSET_ERROR_INVALID_ARGUMENT for NULL package, or
 *         UASSET_ERROR_MALFORMED_STRUCTURE for an unsatisfied required alignment.
 */
UASSET_API uasset_status uasset_package_validate_alignment(const uasset_package* package,
                                                           uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_ALIGNMENT_INSPECTION_H */
