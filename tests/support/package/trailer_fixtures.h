// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace test_fixtures::trailer {

/** Package/trailer fixture wire constants shared with the structural tests. */
inline constexpr std::uint32_t kPackageTag = 0x9E2A83C1U;
inline constexpr std::size_t kPayloadTocFieldOffset = 296U;
inline constexpr std::size_t kSavedHashOffset = 24U;
inline constexpr std::size_t kSavedHashSize = 20U;
inline constexpr std::size_t kHashFieldEndOffset = kSavedHashOffset + kSavedHashSize;
inline constexpr std::size_t kPayloadHeaderSize = 64U;
inline constexpr std::size_t kTrailerHeaderFixedSize = 28U;
inline constexpr std::size_t kTrailerEntryV1Size = 45U;
inline constexpr std::size_t kTrailerEntryV2Size = 49U;
inline constexpr std::size_t kTrailerFooterSize = 20U;

/** Serialized fields in a synthetic version 1 or 2 trailer lookup entry. */
struct TrailerEntry {
    std::array<std::uint8_t, 20> identifier{};
    std::int64_t offset_in_file = 0;
    std::uint64_t compressed_size = 0;
    std::uint64_t raw_size = 0;
    std::uint16_t flags = 0;
    std::uint16_t filter_flags = 0;
    std::uint8_t access_mode = 0;
};

/** Constructs an encoded Method=None buffer for original synthetic raw bytes. */
std::vector<std::uint8_t> build_uncompressed_buffer(const std::vector<std::uint8_t>& raw);

/** Encodes supplied lookup entries and literal data as a versioned synthetic trailer. */
std::vector<std::uint8_t> build_trailer(std::int32_t version,
                                        const std::vector<TrailerEntry>& entries,
                                        const std::vector<std::uint8_t>& payload_data,
                                        bool byte_swapped = false);

/** Constructs a deterministic lookup identifier for a test entry. */
std::array<std::uint8_t, 20> make_identifier(std::uint8_t seed);

/** Creates a local lookup entry at offset zero; tests may set another offset. */
TrailerEntry make_local_entry(std::uint8_t seed, std::uint64_t compressed_size,
                              std::uint64_t raw_size);

/** Appends a synthetic trailer and updates the corresponding summary fields. */
std::vector<std::uint8_t> attach_trailer(std::vector<std::uint8_t> package,
                                         const std::vector<std::uint8_t>& trailer);

/** Overwrites an in-bounds little-endian fixture word with the given value. */
void patch_u64(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value);

} // namespace test_fixtures::trailer
