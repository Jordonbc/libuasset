#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <libuasset/advanced/package/alignment_inspection.h>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/**
 * One source layout span with its documented alignment requirement.
 */
struct AlignmentSpan {
    /** Public span kind classification. */
    uasset_alignment_span_kind kind = UASSET_ALIGNMENT_SPAN_SUMMARY;
    /** Documented start alignment requirement. */
    uasset_alignment_requirement requirement = UASSET_ALIGNMENT_REQUIREMENT_NONE;
    /** Zero-based index within repeated span kinds. */
    std::uint32_t item_index = 0U;
    /** Span start offset in the original package buffer. */
    std::uint64_t offset = 0U;
    /** Span byte length. */
    std::uint64_t size = 0U;
};

/**
 * Read-only summary of source layout alignment facts for a package.
 */
struct AlignmentReport {
    /** True when the package has a loaded source buffer to inspect. */
    bool applicable = false;
    /** True when every documented required alignment holds. */
    bool alignment_checks_passed = false;
    /** True when an optional offset table is present. */
    bool offset_table_present = false;
    /** Number of reported primary and overflow offset table blocks. */
    std::size_t offset_table_block_count = 0U;
    /** Number of reported minimal alignment padding spans. */
    std::size_t alignment_padding_count = 0U;
    /** Original package buffer size in bytes. */
    std::uint64_t file_size = 0U;
    /** Parsed summary end offset. */
    std::uint64_t summary_end_offset = 0U;
    /** Primary offset table start offset, or zero when absent. */
    std::uint64_t offset_table_offset = 0U;
    /** Primary offset table end offset, or zero when absent. */
    std::uint64_t offset_table_end_offset = 0U;
    /** Summary BulkDataStartOffset value. */
    std::int64_t bulk_data_start_offset = -1;
    /** Nonempty layout spans in ascending offset order. */
    std::vector<AlignmentSpan> spans;
};

/**
 * Collects nonempty interpreted source layout spans in ascending offset order.
 *
 * Returns an empty vector for packages without a loaded source buffer.
 *
 * @param package Parsed package to inspect.
 * @return Sorted span list.
 */
std::vector<AlignmentSpan> collect_alignment_spans(const Package& package);

/**
 * Collects layout spans and computes alignment counts and check status.
 *
 * @param package Parsed package to inspect.
 * @return Read-only alignment report.
 */
AlignmentReport inspect_package_alignment(const Package& package);

/**
 * Validates documented alignment requirements for a package source layout.
 *
 * Packages without a loaded source layout have no applicable checks and
 * succeed. Only explicit documented requirements are enforced.
 *
 * @param package Parsed package to validate.
 * @return Empty Status when valid, or malformed_structure on a failed check.
 */
Status validate_package_alignment(const Package& package);

} // namespace libuasset
