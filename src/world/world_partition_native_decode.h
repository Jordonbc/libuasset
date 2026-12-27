// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/** Private decoded UWorldPartition native prefix. Presence fields are booleans. */
struct WorldPartitionNativeDecode {
    std::uint32_t archive_mode = 0U;
    bool has_cooked = false;
    bool is_cooked = false;
    bool has_streaming_policy = false;
    bool has_cooked_streaming_policy = false;
    std::int32_t streaming_policy_ref = 0;
    bool has_external_data_layer_manager = false;
    std::int32_t external_data_layer_manager_ref = 0;
    bool has_generated_package_names = false;
    std::vector<std::string> generated_names;
    bool has_is_pie = false;
    bool is_pie = false;
    std::uint64_t native_end_offset = 0U;
};

/** Decodes a UWorldPartition native prefix; archive_mode 0 normal, 1 PIE duplicate. */
ValueResult<WorldPartitionNativeDecode>
decode_world_partition_native(const Package& package, std::span<const std::uint8_t> bytes,
                              std::uint32_t archive_mode,
                              bool include_streaming_policy_on_cook_gate);

/** Resolves an export's class path and requires /Script/Engine.WorldPartition. */
Status require_world_partition_export(const Package& package, std::uint32_t export_index);

} // namespace libuasset
