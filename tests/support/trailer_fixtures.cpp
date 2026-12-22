#include "support/trailer_fixtures.h"

#include <span>

#include "blake3.h"

namespace test_fixtures::trailer {
namespace {

constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL;
constexpr std::uint64_t kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
constexpr std::uint32_t kCompressedBufferMagic = 0xB7756362U;
constexpr std::size_t kPayloadCrcFieldOffset = 4U;
constexpr std::size_t kPayloadCrcCoveredOffset = 8U;
constexpr std::size_t kPayloadCrcCoveredSize = 56U;
constexpr std::uint32_t kCrc32Initial = 0xFFFFFFFFU;
constexpr std::uint32_t kCrc32Polynomial = 0x04C11DB7U;
constexpr std::uint32_t kCrc32TopBit = 0x80000000U;
constexpr std::size_t kBitsPerByte = 8U;
constexpr std::uint32_t kByteMask = 0xFFU;

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}
void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}
void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        append_u8(out, static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}
void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}
void append_be_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
}
void append_be_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        const unsigned int byte_shift = 56U - shift;
        append_u8(out, static_cast<std::uint8_t>((value >> byte_shift) & 0xFFU));
    }
}

void update_saved_hash(std::vector<std::uint8_t>& bytes, std::size_t hash_end) {
    for (std::size_t index = kSavedHashOffset; index < kHashFieldEndOffset; ++index) {
        bytes[index] = 0;
    }
    const std::array<std::uint8_t, kSavedHashSize> digest = libuasset::blake3_20(
        std::span<const std::uint8_t>(bytes.data(), hash_end));
    for (std::size_t index = 0; index < kSavedHashSize; ++index) {
        bytes[kSavedHashOffset + index] = digest[index];
    }
}
std::uint32_t crc32_mpeg(std::span<const std::uint8_t> data) {
    std::uint32_t crc = kCrc32Initial;
    for (std::uint8_t byte : data) {
        crc ^= static_cast<std::uint32_t>(byte) << 24U;
        for (unsigned int bit = 0; bit < kBitsPerByte; ++bit) {
            if ((crc & kCrc32TopBit) != 0U) {
                crc = (crc << 1U) ^ kCrc32Polynomial;
            } else {
                crc <<= 1U;
            }
        }
    }
    return crc;
}

} // namespace

void patch_u64(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value) {
    if (offset > data.size() || data.size() - offset < sizeof(std::uint64_t)) {
        return;
    }
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        data[offset + (shift / 8U)] =
            static_cast<std::uint8_t>((value >> shift) & 0xFFU);
    }
}

std::vector<std::uint8_t> build_uncompressed_buffer(
    const std::vector<std::uint8_t>& raw) {
    std::vector<std::uint8_t> buffer;
    buffer.reserve(kPayloadHeaderSize + raw.size());
    append_be_u32(buffer, kCompressedBufferMagic);
    append_be_u32(buffer, 0U); // Crc32 placeholder, patched below.
    append_u8(buffer, 0U);     // Method: None
    append_u8(buffer, 0U);     // Compressor
    append_u8(buffer, 0U);     // CompressionLevel
    append_u8(buffer, 0U);     // BlockSizeExponent
    append_be_u32(buffer, 1U); // BlockCount
    append_be_u64(buffer, static_cast<std::uint64_t>(raw.size()));
    append_be_u64(buffer, static_cast<std::uint64_t>(kPayloadHeaderSize + raw.size()));
    const std::array<std::uint8_t, 32> raw_hash = libuasset::blake3_32(
        std::span<const std::uint8_t>(raw.data(), raw.size()));
    for (std::uint8_t byte : raw_hash) {
        buffer.push_back(byte);
    }
    const std::uint32_t crc = crc32_mpeg(
        std::span<const std::uint8_t>(buffer.data() + kPayloadCrcCoveredOffset,
                                      kPayloadCrcCoveredSize));
    buffer[kPayloadCrcFieldOffset] = static_cast<std::uint8_t>((crc >> 24U) & kByteMask);
    buffer[kPayloadCrcFieldOffset + 1U] =
        static_cast<std::uint8_t>((crc >> 16U) & kByteMask);
    buffer[kPayloadCrcFieldOffset + 2U] = static_cast<std::uint8_t>((crc >> 8U) & kByteMask);
    buffer[kPayloadCrcFieldOffset + 3U] = static_cast<std::uint8_t>(crc & kByteMask);
    buffer.insert(buffer.end(), raw.begin(), raw.end());
    return buffer;
}

std::vector<std::uint8_t> build_trailer(
    std::int32_t version, const std::vector<TrailerEntry>& entries,
    const std::vector<std::uint8_t>& payload_data) {
    const std::uint64_t entry_width =
        version == 1 ? kTrailerEntryV1Size : kTrailerEntryV2Size;
    const std::uint32_t header_length = static_cast<std::uint32_t>(
        kTrailerHeaderFixedSize + entry_width * entries.size());
    std::vector<std::uint8_t> trailer;
    append_u64(trailer, kTrailerHeaderMagic);
    append_i32(trailer, version);
    append_u32(trailer, header_length);
    append_u64(trailer, static_cast<std::uint64_t>(payload_data.size()));
    append_i32(trailer, static_cast<std::int32_t>(entries.size()));
    for (const TrailerEntry& entry : entries) {
        for (std::uint8_t byte : entry.identifier) {
            trailer.push_back(byte);
        }
        append_i64(trailer, entry.offset_in_file);
        append_u64(trailer, entry.compressed_size);
        append_u64(trailer, entry.raw_size);
        if (version == 2) {
            append_u16(trailer, entry.flags);
            append_u16(trailer, entry.filter_flags);
        }
        append_u8(trailer, entry.access_mode);
    }
    trailer.insert(trailer.end(), payload_data.begin(), payload_data.end());
    append_u64(trailer, kTrailerFooterMagic);
    append_u64(trailer, static_cast<std::uint64_t>(header_length) +
                            static_cast<std::uint64_t>(payload_data.size()) +
                            kTrailerFooterSize);
    append_u32(trailer, kPackageTag);
    return trailer;
}
std::array<std::uint8_t, 20> make_identifier(std::uint8_t seed) {
    std::array<std::uint8_t, 20> identifier{};
    for (std::size_t index = 0; index < identifier.size(); ++index) {
        identifier[index] = static_cast<std::uint8_t>(seed + index);
    }
    return identifier;
}

TrailerEntry make_local_entry(std::uint8_t seed, std::uint64_t compressed_size,
                              std::uint64_t raw_size) {
    TrailerEntry entry;
    entry.identifier = make_identifier(seed);
    entry.offset_in_file = 0;
    entry.compressed_size = compressed_size;
    entry.raw_size = raw_size;
    entry.flags = 0;
    entry.filter_flags = 1;
    entry.access_mode = 0;
    return entry;
}
std::vector<std::uint8_t> attach_trailer(std::vector<std::uint8_t> package,
                                         const std::vector<std::uint8_t>& trailer) {
    const std::size_t trailer_offset = package.size();
    package.insert(package.end(), trailer.begin(), trailer.end());
    patch_u64(package, kPayloadTocFieldOffset, static_cast<std::uint64_t>(trailer_offset));
    update_saved_hash(package, trailer_offset);
    return package;
}

} // namespace test_fixtures::trailer
