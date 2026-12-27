// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

namespace libuasset {

/** Export table script-offset invariant. The gate is taken from the stored
 * package version, not from caller-supplied export metadata. An unavailable
 * script span is exactly (0,0); every actual span is nonempty. This validates
 * only the envelope and does not reinterpret its payload. */
inline constexpr const char* export_script_span_error(bool stores_offsets, std::int64_t start,
                                                      std::int64_t end,
                                                      std::uint64_t payload_size) noexcept {
    if (start == 0 && end == 0) {
        return nullptr;
    }
    if (!stores_offsets) {
        return "Package version does not store export script offsets; both must be 0";
    }
    if (start < 0 || end < 0) {
        return "Export script offsets cannot be negative";
    }
    if (start == end) {
        return "An empty export script range must use offsets (0, 0)";
    }
    if (start > end) {
        return "Export script start offset exceeds the end offset";
    }
    if (static_cast<std::uint64_t>(end) > payload_size) {
        return "Export script end offset exceeds the payload size";
    }
    return nullptr;
}

} // namespace libuasset
