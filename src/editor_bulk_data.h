#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "bulk_data.h"
#include "error.h"

namespace libuasset {

/** Placement branch classification matching public enum values. */
enum class EditorBulkBranch : std::uint32_t {
    trailer = 0U,
    virtualized_or_cooked = 1U,
    legacy_reference = 2U,
    workspace_reference = 3U,
    sidecar_legacy = 4U,
    self_contained_inline = 5U,
    additional_data = 6U,
    unknown = 7U,
};

/** Classified editor bulk placement result. */
struct EditorBulkPlacement {
    EditorBulkBranch branch = EditorBulkBranch::unknown;
    std::uint32_t flags = 0U;
    bool has_offset_in_file = false;
    bool conflicting_trailer_virtualized = false;
    bool legacy_file_is_compressed = false;
    std::int64_t offset_in_file = 0;
    std::int64_t payload_size = 0;
    bool payload_at_offset_in_file = false;
    bool requires_trailer_lookup = false;
    bool requires_external_source = false;
};

/**
 * Decodes a prefix and classifies its placement branch.
 */
ValueResult<std::size_t> classify_editor_bulk(std::span<const std::uint8_t> data, bool swapped,
                                              std::uint64_t stream_position_after_record,
                                              EditorBulkPlacement& out);

/**
 * Derives converted editor bulk flags from legacy generic bulk flags.
 */
std::uint32_t legacy_editor_bulk_flags(std::uint32_t legacy_flags,
                                       bool legacy_key_was_guid_derived) noexcept;

/**
 * Returns the serialized record byte length for decoded bulk flags.
 */
std::size_t bulk_record_wire_size(const BulkRecordInfo& record) noexcept;

} // namespace libuasset
