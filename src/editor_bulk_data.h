#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bulk_data.h"
#include "error.h"

namespace libuasset {

struct Package;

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
    std::array<std::uint8_t, 20> payload_content_id{};
};

/** Resolution outcome for a persisted FEditorBulkData record. */
enum class EditorBulkResolution : std::uint32_t {
    resolved = 0U,
    unresolvable_trailer_absent = 1U,
    unresolvable_trailer_entry_absent = 2U,
    unresolvable_referenced = 3U,
    unresolvable_virtualized = 4U,
    unresolvable_external = 5U,
    unresolvable_workspace = 6U,
    unresolvable_sidecar = 7U,
};

/** Package-aware validation result for one persisted FEditorBulkData record. */
struct EditorBulkValidation {
    EditorBulkPlacement placement;
    EditorBulkResolution resolution = EditorBulkResolution::resolved;
    bool payload_content_id_verified = false;
    bool has_trailer_entry = false;
    std::int64_t trailer_entry_index = -1;
    std::uint64_t payload_file_offset = 0U;
    std::uint64_t stored_payload_offset = 0U;
    std::uint64_t stored_payload_size = 0U;
};

/**
 * Decodes a prefix and classifies its placement branch.
 */
ValueResult<std::size_t> classify_editor_bulk(std::span<const std::uint8_t> data, bool swapped,
                                              std::uint64_t stream_position_after_record,
                                              EditorBulkPlacement& out);

/**
 * Validates a persisted editor bulk record against its package and trailer.
 *
 * Structural flag-combination and bounds rules are enforced as errors. Missing
 * trailer metadata and documented external/reference forms return success with
 * an explicit unresolvable resolution outcome. Resolvable payload bytes are
 * bounds-checked and method-None raw payloads are verified against the stored
 * content identifier. No decompression is performed. The out parameter is
 * modified only on success.
 */
ValueResult<std::size_t> validate_editor_bulk_in_package(const Package& package,
                                                         std::span<const std::uint8_t> data,
                                                         bool swapped,
                                                         std::uint64_t stream_position_after_record,
                                                         EditorBulkValidation& out);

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
