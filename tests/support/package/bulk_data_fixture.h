// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "support/package/golden_packages.h"

namespace test_fixtures::bulk_data {

inline constexpr std::size_t kBulkDataStartFieldOffset = 268U;
inline constexpr std::size_t kF6ExportEndOffset = 725U;
inline constexpr std::uint64_t kInsertedBulkSize = 8U;

/** Appends a little-endian 32-bit value. */
inline void append_le32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends a little-endian 64-bit value. */
inline void append_le64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends a big-endian 32-bit value. */
inline void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 32U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

/** Appends a big-endian 64-bit value. */
inline void append_be64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 64U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

/** Builds a minimal F6 package with an opaque bulk region before the end tag. */
inline std::vector<std::uint8_t> build_bulk_fixture() {
    const std::vector<std::uint8_t> base = build_f6_base_package();
    const std::vector<std::uint8_t> bulk = {0x10U, 0x20U, 0x30U, 0x40U, 0x50U, 0x60U, 0x70U, 0x80U};
    std::vector<std::uint8_t> bytes;
    bytes.reserve(base.size() + bulk.size());
    bytes.insert(bytes.end(), base.begin(),
                 base.begin() + static_cast<std::ptrdiff_t>(kF6ExportEndOffset));
    bytes.insert(bytes.end(), bulk.begin(), bulk.end());
    bytes.insert(bytes.end(), base.begin() + static_cast<std::ptrdiff_t>(kF6ExportEndOffset),
                 base.end());
    for (unsigned int shift = 0U; shift < 64U; shift += 8U) {
        bytes[kBulkDataStartFieldOffset + shift / 8U] =
            static_cast<std::uint8_t>((kF6ExportEndOffset >> shift) & 0xFFU);
    }
    return bytes;
}

} // namespace test_fixtures::bulk_data
