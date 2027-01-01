// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_MERGE_H
#define LIBUASSET_ADVANCED_PACKAGE_MERGE_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One conflict or audit-recorded automatic resolution from Specifications/26.
 *
 * Fixed-capacity output record; it is not extended by trailing fields. String
 * fields are NUL-terminated and truncated when needed. */
typedef struct uasset_package_merge_conflict {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the difference was auto-resolved by an explicit policy. */
    uint8_t auto_resolved;
    /** Nonzero when editor metadata/registry data was preserved stale. */
    uint8_t metadata_stale;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Machine-readable conflict category, NUL-terminated and truncated when needed. */
    char category[64];
    /** Canonical object path when known, NUL-terminated and truncated. */
    char object_path[256];
    /** Property path/container context when known, NUL-terminated and truncated. */
    char property_path[256];
    /** Base value or opaque descriptor, NUL-terminated and truncated. */
    char base_value[256];
    /** Ours value or opaque descriptor, NUL-terminated and truncated. */
    char ours_value[256];
    /** Theirs value or opaque descriptor, NUL-terminated and truncated. */
    char theirs_value[256];
    /** Applied resolution when auto_resolved is nonzero, NUL-terminated and truncated. */
    char resolution[128];
} uasset_package_merge_conflict;

/** Owned read-only report for one three-way package merge. */
typedef struct uasset_package_merge_report uasset_package_merge_report;

/**
 * Merges two divergent derivatives of one common base package.
 *
 * Rejects cooked, unversioned and compressed inputs and mismatched package
 * identities. Uses semantic comparison to classify changes and emits validated
 * merged bytes only for fast-forward, identical-change or disjoint
 * tagged-property merges on a common object graph; all other differences are
 * reported as unresolved conflicts with no output. Never writes a destination
 * file or loads external packages. On success the caller owns *out_report and
 * releases it with uasset_package_merge_report_release; on failure *out_report
 * is unchanged.
 *
 * @param base Non-NULL common base package handle.
 * @param ours Non-NULL first derivative package handle.
 * @param theirs Non-NULL second derivative package handle.
 * @param out_report Required output receiving the owned report on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null arguments, or a
 *         structured merge failure status for rejected/invalid inputs.
 * @note Fixed-capacity string fields in reported conflict records are
 *       NUL-terminated and truncated when needed.
 */
UASSET_API uasset_status uasset_package_merge(const uasset_package* base,
                                              const uasset_package* ours,
                                              const uasset_package* theirs,
                                              uasset_package_merge_report** out_report,
                                              uasset_error* error);

/**
 * Returns the merged package bytes when the report produced output.
 *
 * On success the caller owns *out_data and releases it with
 * uasset_buffer_release. Outputs are unchanged on failure.
 *
 * @param report Non-NULL merge report handle.
 * @param out_data Required output receiving the owned merged buffer.
 * @param out_size Required output receiving the buffer byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null arguments,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION when unresolved conflicts
 *         prevented output, or UASSET_ERROR_INTERNAL on allocation failure.
 */
UASSET_API uasset_status
uasset_package_merge_report_get_output(const uasset_package_merge_report* report,
                                       uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Returns the number of unresolved conflicts in a report.
 *
 * @param report Merge report handle; NULL returns 0.
 * @return Unresolved conflict count, or 0 for NULL.
 */
UASSET_API uint32_t
uasset_package_merge_report_conflict_count(const uasset_package_merge_report* report);

/**
 * Returns the number of audit-recorded automatic resolutions in a report.
 *
 * @param report Merge report handle; NULL returns 0.
 * @return Automatic resolution count, or 0 for NULL.
 */
UASSET_API uint32_t
uasset_package_merge_report_auto_resolution_count(const uasset_package_merge_report* report);

/**
 * Reports whether editor metadata/registry sections were preserved stale.
 *
 * @param report Merge report handle; NULL reports 0.
 * @return Nonzero when metadata was preserved stale, 0 otherwise or for NULL.
 */
UASSET_API uint8_t
uasset_package_merge_report_metadata_stale(const uasset_package_merge_report* report);

/**
 * Copies one unresolved conflict record.
 *
 * The library sets struct_size on the filled record.
 *
 * @param report Non-NULL merge report handle.
 * @param index Zero-based unresolved conflict index.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status
uasset_package_merge_report_get_conflict(const uasset_package_merge_report* report, uint32_t index,
                                         uasset_package_merge_conflict* out, uasset_error* error);

/**
 * Copies one automatic resolution record.
 *
 * The library sets struct_size on the filled record.
 *
 * @param report Non-NULL merge report handle.
 * @param index Zero-based automatic resolution index.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status uasset_package_merge_report_get_auto_resolution(
    const uasset_package_merge_report* report, uint32_t index, uasset_package_merge_conflict* out,
    uasset_error* error);

/**
 * Releases a merge report and its owned records.
 *
 * @param report Report to release; NULL is accepted.
 * @note Does not report errors.
 */
UASSET_API void uasset_package_merge_report_release(uasset_package_merge_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_MERGE_H */
