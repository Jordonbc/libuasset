// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_COMPARISON_H
#define LIBUASSET_ADVANCED_PACKAGE_COMPARISON_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Explicit comparison profile from Specifications/25-Semantic-Comparison.md section 4. */
typedef enum uasset_comparison_profile {
    /** Object graph, non-editor-only properties, dependencies and payload content. */
    UASSET_COMPARISON_CONTENT = 0,
    /** Additionally compares editor metadata sections and editor-only values. */
    UASSET_COMPARISON_FULL_EDITOR = 1,
    /** Compares versions, custom versions and persistent package flags only. */
    UASSET_COMPARISON_COMPATIBILITY = 2,
    /** Exact binary equality only. */
    UASSET_COMPARISON_BYTE = 3
} uasset_comparison_profile;

/** Aggregate byte/semantic verdicts and counts for one comparison. */
typedef struct uasset_comparison_summary {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_comparison_profile value used for the report. */
    uint32_t profile;
    /** Nonzero when the compared package bytes are identical. */
    uint8_t byte_identical;
    /** Nonzero when no semantic differences were found in the selected profile. */
    uint8_t semantic_equal;
    /** Nonzero when first_diff_offset is meaningful. */
    uint8_t has_first_diff_offset;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Offset of the first differing byte when has_first_diff_offset is nonzero. */
    uint64_t first_diff_offset;
    /** Number of grouped byte difference ranges. */
    uint32_t byte_range_count;
    /** Number of structured semantic differences. */
    uint32_t difference_count;
    /** Number of observed normalization reasons. */
    uint32_t normalization_reason_count;
    /** Number of opaque/unknown region markers. */
    uint32_t opaque_marker_count;
} uasset_comparison_summary;

/** One grouped byte difference range with section attribution.
 *
 * Fixed-capacity output record; it is not extended by trailing fields. String
 * fields are NUL-terminated and truncated when needed. */
typedef struct uasset_comparison_byte_range {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Start offset of the differing range. */
    uint64_t offset;
    /** End offset (exclusive) of the differing range. */
    uint64_t end;
    /** Logical section containing the range, NUL-terminated and truncated when needed. */
    char section[64];
} uasset_comparison_byte_range;

/** One structured comparison difference.
 *
 * Fixed-capacity output record; it is not extended by trailing fields. String
 * fields are NUL-terminated and truncated when needed. */
typedef struct uasset_comparison_difference {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the difference does not change semantics. */
    uint8_t representational;
    /** Nonzero when at least one side could not be decoded. */
    uint8_t opaque;
    /** Nonzero when offset is meaningful. */
    uint8_t has_offset;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Byte offset in the left package when has_offset is nonzero. */
    uint64_t offset;
    /** Machine-readable difference category, NUL-terminated and truncated when needed. */
    char category[64];
    /** Logical section where the difference was found, NUL-terminated and truncated. */
    char section[64];
    /** Canonical object/package path when known, NUL-terminated and truncated. */
    char object_path[256];
    /** Property path including container context when known, NUL-terminated and truncated. */
    char property_path[256];
    /** Left decoded value or opaque descriptor, NUL-terminated and truncated. */
    char left[256];
    /** Right decoded value or opaque descriptor, NUL-terminated and truncated. */
    char right[256];
} uasset_comparison_difference;

/** One marker describing a region that could not be decoded completely.
 *
 * Fixed-capacity output record; it is not extended by trailing fields. String
 * fields are NUL-terminated and truncated when needed. */
typedef struct uasset_comparison_opaque_marker {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the opaque bytes/identity matched on both sides. */
    uint8_t equal;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Region category, NUL-terminated and truncated when needed. */
    char category[64];
    /** Canonical object path when known, NUL-terminated and truncated when needed. */
    char object_path[256];
    /** Short descriptor of the opaque bytes, NUL-terminated and truncated when needed. */
    char descriptor[256];
} uasset_comparison_opaque_marker;

/** Owned read-only comparison report for one package pair. */
typedef struct uasset_package_comparison_report uasset_package_comparison_report;

/**
 * Compares two packages under an explicit profile.
 *
 * Both verdicts are reported separately: byte equality requires identical
 * stored bytes; semantic equality resolves names, indices and object paths
 * through each package's own tables and normalizes representation choices.
 * Undecodable/opaque regions are reported as opaque rather than asserted equal.
 * Input packages are not modified and no external packages are loaded.
 * On success the caller owns *out_report and releases it with
 * uasset_package_comparison_report_release; on failure *out_report is
 * unchanged.
 *
 * @param left Non-NULL left package handle.
 * @param right Non-NULL right package handle.
 * @param profile Explicit comparison profile value; unknown values are rejected.
 * @param out_report Required output receiving the owned report on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         unknown profile, or a structured comparison failure status.
 * @note Fixed-capacity string fields in report records are NUL-terminated and
 *       truncated when needed.
 */
UASSET_API uasset_status uasset_package_compare(const uasset_package* left,
                                                const uasset_package* right,
                                                uasset_comparison_profile profile,
                                                uasset_package_comparison_report** out_report,
                                                uasset_error* error);

/**
 * Copies aggregate verdicts and counts.
 *
 * The library sets struct_size on the filled record.
 *
 * @param report Non-NULL comparison report handle.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null arguments.
 */
UASSET_API uasset_status
uasset_package_comparison_get_summary(const uasset_package_comparison_report* report,
                                      uasset_comparison_summary* out, uasset_error* error);

/**
 * Copies one grouped byte difference range in ascending offset order.
 *
 * The library sets struct_size on the filled record.
 *
 * @param report Non-NULL comparison report handle.
 * @param index Zero-based byte range index.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status uasset_package_comparison_get_byte_range(
    const uasset_package_comparison_report* report, uint32_t index,
    uasset_comparison_byte_range* out, uasset_error* error);

/**
 * Copies one structured semantic difference.
 *
 * The library sets struct_size on the filled record; oversized strings are
 * truncated to the fixed field capacity.
 *
 * @param report Non-NULL comparison report handle.
 * @param index Zero-based difference index.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status uasset_package_comparison_get_difference(
    const uasset_package_comparison_report* report, uint32_t index,
    uasset_comparison_difference* out, uasset_error* error);

/**
 * Copies one observed normalization reason as an owned string.
 *
 * @param report Non-NULL comparison report handle.
 * @param index Zero-based normalization reason index.
 * @param out Non-NULL owned string output; release with uasset_string_release.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status uasset_package_comparison_get_normalization_reason(
    const uasset_package_comparison_report* report, uint32_t index, uasset_string* out,
    uasset_error* error);

/**
 * Copies one opaque/unknown region marker.
 *
 * The library sets struct_size on the filled record; oversized strings are
 * truncated to the fixed field capacity.
 *
 * @param report Non-NULL comparison report handle.
 * @param index Zero-based opaque marker index.
 * @param out Non-NULL destination overwritten on success; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for null arguments or an
 *         out-of-range index.
 */
UASSET_API uasset_status uasset_package_comparison_get_opaque_marker(
    const uasset_package_comparison_report* report, uint32_t index,
    uasset_comparison_opaque_marker* out, uasset_error* error);

/**
 * Releases a comparison report and its owned records.
 *
 * @param report Report to release; NULL is accepted.
 * @note Does not report errors.
 */
UASSET_API void uasset_package_comparison_report_release(uasset_package_comparison_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_COMPARISON_H */
