// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/** Private span kind classification matching public enum values. */
enum class AlignmentSpanKind : std::uint32_t {
    /** Parsed package summary bytes. */
    summary = 1U,
    /** Primary optional offset table block. */
    offset_table_primary = 2U,
    /** One overflow optional offset table block. */
    offset_table_overflow = 3U,
    /** Minimal alignment bytes before a 4-byte-aligned primary offset table. */
    offset_table_padding = 4U,
    /** Serialized name table. */
    name_table = 5U,
    /** Serialized soft object path table. */
    soft_object_paths = 6U,
    /** Serialized gatherable text section. */
    gatherable_text = 7U,
    /** Serialized package localization metadata section. */
    metadata = 8U,
    /** Serialized import table. */
    import_table = 9U,
    /** Serialized export table. */
    export_table = 10U,
    /** Serialized per-export depends map. */
    depends_map = 11U,
    /** Serialized soft package reference list. */
    soft_package_references = 12U,
    /** Serialized searchable names section. */
    searchable_names = 13U,
    /** Serialized import type hierarchy section. */
    import_type_hierarchies = 14U,
    /** Serialized thumbnail table. */
    thumbnail_table = 15U,
    /** One thumbnail payload range. */
    thumbnail_payload = 16U,
    /** Main asset registry section bytes. */
    asset_registry = 17U,
    /** Asset registry dependency data section bytes. */
    asset_registry_dependencies = 18U,
    /** Serialized world tile info section. */
    world_tile_info = 19U,
    /** Serialized preload dependency array. */
    preload_dependencies = 20U,
    /** One serialized export payload range. */
    export_payload = 21U,
};

/** Private documented alignment requirement matching public enum values. */
enum class AlignmentRequirement : std::uint32_t {
    /** No explicit start alignment is specified for the span. */
    none = 0U,
    /** Span start must be 4-byte aligned (optional offset table blocks). */
    four_byte = 1U,
};

/**
 * One source layout span with its documented alignment requirement.
 */
struct AlignmentSpan {
    /** Private span kind classification. */
    AlignmentSpanKind kind = AlignmentSpanKind::summary;
    /** Documented start alignment requirement. */
    AlignmentRequirement requirement = AlignmentRequirement::none;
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
