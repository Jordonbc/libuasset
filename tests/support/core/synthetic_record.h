// SPDX-License-Identifier: MPL-2.0

#pragma once

// Test-only synthetic record format used to exercise the testing infrastructure.
// This is not part of libuasset's production asset functionality.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <ostream>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <rapidcheck.h>

namespace test_fixtures {

struct SyntheticRecord {
    std::vector<std::uint8_t> payload;

    friend bool operator==(const SyntheticRecord&, const SyntheticRecord&) = default;
};

enum class SyntheticParseError {
    too_short,
    bad_magic,
    unsupported_version,
    size_mismatch,
    checksum_mismatch,
};

inline constexpr std::size_t kSyntheticHeaderSize = 4 + 2 + 4;
inline constexpr std::size_t kSyntheticChecksumSize = 4;
inline constexpr std::uint16_t kSyntheticVersion = 1;

inline std::uint32_t checksum32(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t hash = 2166136261U;
    for (const std::uint8_t byte : bytes) {
        hash ^= byte;
        hash *= 16777619U;
    }
    return hash;
}

inline void append_u16_le(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFFU));
}

inline void append_u32_le(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFFU));
}

inline std::uint16_t read_u16_le(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(bytes[offset]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
}

inline std::uint32_t read_u32_le(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

inline std::vector<std::uint8_t> serialize(const SyntheticRecord& record) {
    if (record.payload.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::length_error("synthetic record payload is too large");
    }

    std::vector<std::uint8_t> bytes;
    bytes.reserve(kSyntheticHeaderSize + record.payload.size() + kSyntheticChecksumSize);
    bytes.insert(bytes.end(), {'L', 'U', 'R', '1'});
    append_u16_le(bytes, kSyntheticVersion);
    append_u32_le(bytes, static_cast<std::uint32_t>(record.payload.size()));
    bytes.insert(bytes.end(), record.payload.begin(), record.payload.end());
    append_u32_le(bytes, checksum32(bytes));
    return bytes;
}

inline std::expected<SyntheticRecord, SyntheticParseError>
parse(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < kSyntheticHeaderSize + kSyntheticChecksumSize) {
        return std::unexpected(SyntheticParseError::too_short);
    }
    if (bytes[0] != 'L' || bytes[1] != 'U' || bytes[2] != 'R' || bytes[3] != '1') {
        return std::unexpected(SyntheticParseError::bad_magic);
    }
    if (read_u16_le(bytes, 4) != kSyntheticVersion) {
        return std::unexpected(SyntheticParseError::unsupported_version);
    }

    const std::uint32_t payload_size = read_u32_le(bytes, 6);
    const std::uint64_t expected_size = static_cast<std::uint64_t>(kSyntheticHeaderSize) +
                                        static_cast<std::uint64_t>(payload_size) +
                                        static_cast<std::uint64_t>(kSyntheticChecksumSize);
    if (expected_size != static_cast<std::uint64_t>(bytes.size())) {
        return std::unexpected(SyntheticParseError::size_mismatch);
    }

    const std::size_t checksum_offset =
        kSyntheticHeaderSize + static_cast<std::size_t>(payload_size);
    const std::uint32_t stored_checksum = read_u32_le(bytes, checksum_offset);
    const std::uint32_t computed_checksum = checksum32(bytes.first(checksum_offset));
    if (stored_checksum != computed_checksum) {
        return std::unexpected(SyntheticParseError::checksum_mismatch);
    }

    SyntheticRecord record;
    record.payload.assign(bytes.begin() + static_cast<std::ptrdiff_t>(kSyntheticHeaderSize),
                          bytes.begin() + static_cast<std::ptrdiff_t>(checksum_offset));
    return record;
}

inline std::vector<std::uint8_t> apply_mutation(std::vector<std::uint8_t> bytes, int kind,
                                                std::size_t position, std::uint8_t value,
                                                std::size_t length) {
    switch (kind) {
    case 0: { // Flip a bit.
        if (bytes.empty()) {
            bytes.push_back(value);
        } else {
            const std::size_t index = position % bytes.size();
            bytes[index] = static_cast<std::uint8_t>(bytes[index] ^ (1U << (value % 8U)));
        }
        break;
    }
    case 1: { // Replace a byte.
        if (bytes.empty()) {
            bytes.push_back(value);
        } else {
            bytes[position % bytes.size()] = value;
        }
        break;
    }
    case 2: { // Insert a byte.
        const std::size_t index = position % (bytes.size() + 1);
        bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(index), value);
        break;
    }
    case 3: { // Erase a byte.
        if (!bytes.empty()) {
            bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(position % bytes.size()));
        }
        break;
    }
    case 4: { // Truncate.
        const std::size_t new_size = position % (bytes.size() + 1);
        bytes.resize(new_size);
        break;
    }
    case 5: { // Append garbage bytes.
        const std::size_t count = (length % 8) + 1;
        for (std::size_t i = 0; i < count; ++i) {
            bytes.push_back(static_cast<std::uint8_t>(value + i));
        }
        break;
    }
    default:
        break;
    }
    return bytes;
}

inline std::ostream& operator<<(std::ostream& out, const SyntheticRecord& record) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    out << "SyntheticRecord{payload=[";
    for (std::size_t i = 0; i < record.payload.size(); ++i) {
        if (i != 0) {
            out << ' ';
        }
        const std::uint8_t byte = record.payload[i];
        out << kHexDigits[(byte >> 4) & 0x0F] << kHexDigits[byte & 0x0F];
    }
    out << "]}";
    return out;
}

} // namespace test_fixtures

namespace rc {

template <> struct Arbitrary<test_fixtures::SyntheticRecord> {
    static Gen<test_fixtures::SyntheticRecord> arbitrary() {
        return gen::map(gen::scale(0.5, gen::arbitrary<std::vector<std::uint8_t>>()),
                        [](std::vector<std::uint8_t> payload) {
                            return test_fixtures::SyntheticRecord{std::move(payload)};
                        });
    }
};

} // namespace rc
