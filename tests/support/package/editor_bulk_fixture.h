#pragma once

#include <libuasset/advanced/package/bulk_editor.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "support/package/golden_packages.h"
#include "support/package/trailer_fixtures.h"

namespace test_fixtures::editor_bulk {

inline constexpr std::size_t kEditorPrefixBytes = 48U;
inline constexpr std::size_t kEditorPrefixOffsetBytes = 56U;
inline constexpr std::uint32_t kTrailerFlags = UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER;
inline constexpr std::uint32_t kHasOffsetFlagMask = UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER |
                                                    UASSET_EDITOR_BULK_FLAG_IS_VIRTUALIZED |
                                                    UASSET_EDITOR_BULK_FLAG_IS_COOKED;
inline constexpr std::uint8_t kMethodNone = 0U;
inline constexpr std::uint8_t kMethodOodle = 3U;
inline constexpr std::uint32_t kCrcInitial = 0xFFFFFFFFU;
inline constexpr std::size_t kCompressedHeaderSize = 64U;
inline constexpr std::size_t kCompressedHeaderCrcOffset = 4U;
inline constexpr std::size_t kCompressedHeaderCrcCoveredOffset = 8U;
inline constexpr std::size_t kCompressedHeaderCrcCoveredSize = 56U;
inline constexpr std::size_t kBlockTableEntryBytes = 4U;
inline constexpr std::size_t kU32Bytes = 4U;

inline void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

inline void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        append_u8(out, static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

inline void append_u32_order(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (!swapped) {
        append_u32(out, value);
        return;
    }
    append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
}

inline void append_u64_order(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    if (!swapped) {
        for (unsigned int shift = 0U; shift < 64U; shift += 8U) {
            append_u8(out, static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
        return;
    }
    for (unsigned int shift = 64U; shift > 0U; shift -= 8U) {
        append_u8(out, static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

inline void append_i64_order(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped) {
    append_u64_order(out, static_cast<std::uint64_t>(value), swapped);
}

inline void put_be32(std::uint8_t* out, std::uint32_t value) {
    for (unsigned int index = 0U; index < kU32Bytes; ++index) {
        out[index] = static_cast<std::uint8_t>((value >> (24U - 8U * index)) & 0xFFU);
    }
}

inline void put_be64(std::uint8_t* out, std::uint64_t value) {
    for (unsigned int index = 0U; index < 8U; ++index) {
        out[index] = static_cast<std::uint8_t>((value >> (56U - 8U * index)) & 0xFFU);
    }
}

inline std::vector<std::uint8_t> build_editor_prefix(std::uint32_t flags, bool swapped,
                                                     const std::array<std::uint8_t, 20>& content_id,
                                                     std::int64_t payload_size,
                                                     std::int64_t offset) {
    std::vector<std::uint8_t> bytes;
    append_u32_order(bytes, flags, swapped);
    append_u32_order(bytes, 0x11111111U, swapped);
    append_u32_order(bytes, 0x22222222U, swapped);
    append_u32_order(bytes, 0x33333333U, swapped);
    append_u32_order(bytes, 0x44444444U, swapped);
    for (const std::uint8_t byte : content_id) {
        bytes.push_back(byte);
    }
    append_i64_order(bytes, payload_size, swapped);
    if ((flags & kHasOffsetFlagMask) == 0U) {
        append_i64_order(bytes, offset, swapped);
    }
    return bytes;
}

inline std::vector<std::uint8_t>
build_trailer_package(const std::vector<test_fixtures::trailer::TrailerEntry>& entries,
                      const std::vector<std::uint8_t>& payload_data) {
    return test_fixtures::trailer::attach_trailer(
        test_fixtures::build_f1_package(),
        test_fixtures::trailer::build_trailer(2, entries, payload_data));
}

inline std::vector<std::uint8_t> insert_before_end_tag(const std::vector<std::uint8_t>& base,
                                                       const std::vector<std::uint8_t>& insert) {
    std::vector<std::uint8_t> bytes = base;
    bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(test_fixtures::kF1EndTagOffset),
                 insert.begin(), insert.end());
    return bytes;
}

inline uasset_package* open_memory_package(const std::vector<std::uint8_t>& bytes) {
    return uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
}

} // namespace test_fixtures::editor_bulk
