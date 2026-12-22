#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "blake3.h"
#include "package.h"
#include "package_writer.h"
#include "support/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL;
constexpr std::uint64_t kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
constexpr std::uint32_t kCompressedBufferMagic = 0xB7756362U;
constexpr std::uint32_t kPackageTag = 0x9E2A83C1U;
constexpr std::size_t kPayloadTocFieldOffset = 296U;
constexpr std::size_t kSavedHashOffset = 24U;
constexpr std::size_t kSavedHashSize = 20U;
constexpr std::size_t kHashFieldEndOffset = kSavedHashOffset + kSavedHashSize;
constexpr std::size_t kPayloadHeaderSize = 64U;
constexpr std::size_t kPayloadCrcFieldOffset = 4U;
constexpr std::size_t kPayloadCrcCoveredOffset = 8U;
constexpr std::size_t kPayloadCrcCoveredSize = 56U;
constexpr std::size_t kTrailerHeaderFixedSize = 28U;
constexpr std::size_t kTrailerEntryV1Size = 45U;
constexpr std::size_t kTrailerEntryV2Size = 49U;
constexpr std::size_t kTrailerFooterSize = 20U;
constexpr std::size_t kFooterLengthFieldOffset = 8U;
constexpr std::size_t kFooterTagOffset = 16U;
constexpr std::size_t kTrailerVersionFieldOffset = 8U;
constexpr std::size_t kTrailerHeaderLengthFieldOffset = 12U;
constexpr std::size_t kTrailerPayloadCountFieldOffset = 24U;
constexpr std::size_t kTrailerEntryOffsetFieldOffset = 20U;
constexpr std::size_t kTrailerEntryCompressedSizeFieldOffset = 28U;
constexpr std::size_t kTrailerEntryRawSizeFieldOffset = 36U;
constexpr std::size_t kTrailerEntryAccessModeV1Offset = 44U;
constexpr std::size_t kTrailerEntryAccessModeV2Offset = 48U;
constexpr std::size_t kSingleEntryV2HeaderSize =
    kTrailerHeaderFixedSize + kTrailerEntryV2Size;
constexpr std::size_t kLocalRawSize = 2U;
constexpr std::size_t kLocalBufferSize = kPayloadHeaderSize + kLocalRawSize;
constexpr std::size_t kLastLocalPayloadByteOffset = kLocalBufferSize - 1U;
constexpr std::size_t kSingleEntryV2TrailerLength =
    kTrailerFooterSize + kTrailerEntryV2Size + kLocalBufferSize;
constexpr std::size_t kPayloadTotalCompressedSizeFieldOffset = 24U;
constexpr std::size_t kBigEndianU64LastByteOffset = 7U;
constexpr std::size_t kEndTagSize = 4U;
constexpr std::int64_t kF6ScriptSerializationEnd = 44;
constexpr std::size_t kPayloadGrowth = 3U;
constexpr std::uint32_t kStoredHashCoverageMask = 0x01U;
constexpr std::uint64_t kVirtualRawSize = 1234U;
constexpr std::uint32_t kCrc32Initial = 0xFFFFFFFFU;
constexpr std::uint32_t kCrc32Polynomial = 0x04C11DB7U;
constexpr std::uint32_t kCrc32TopBit = 0x80000000U;
constexpr std::size_t kBitsPerByte = 8U;
constexpr std::size_t kBitsPerU64 = 64U;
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

void patch_u32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    if (offset + 4U > data.size()) {
        return;
    }
    data[offset] = static_cast<std::uint8_t>(value & 0xFFU);
    data[offset + 1U] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    data[offset + 2U] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    data[offset + 3U] = static_cast<std::uint8_t>((value >> 24U) & 0xFFU);
}

void patch_u64(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        if (offset + (shift / 8U) < data.size()) {
            data[offset + (shift / 8U)] =
                static_cast<std::uint8_t>((value >> shift) & 0xFFU);
        }
    }
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& data, std::size_t offset) {
    if (offset + 4U > data.size()) {
        return 0;
    }
    return static_cast<std::uint32_t>(data[offset]) |
           (static_cast<std::uint32_t>(data[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(data[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(data[offset + 3U]) << 24U);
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

struct TrailerEntry {
    std::array<std::uint8_t, 20> identifier{};
    std::int64_t offset_in_file = 0;
    std::uint64_t compressed_size = 0;
    std::uint64_t raw_size = 0;
    std::uint16_t flags = 0;
    std::uint16_t filter_flags = 0;
    std::uint8_t access_mode = 0;
};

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

libuasset::ValueResult<libuasset::Package> load_package(
    const std::vector<std::uint8_t>& bytes, bool verify_saved_hash) {
    libuasset::OpenOptions options;
    options.verify_saved_hash = verify_saved_hash;
    return libuasset::load_package_from_memory(bytes, options);
}

std::vector<std::uint8_t> build_v2_local_trailer_package(
    const std::vector<std::uint8_t>& base) {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = build_uncompressed_buffer(raw);
    const std::vector<TrailerEntry> entries = {
        make_local_entry(0x10U, static_cast<std::uint64_t>(buffer.size()),
                         static_cast<std::uint64_t>(raw.size())),
    };
    return attach_trailer(base, build_trailer(2, entries, buffer));
}

void test_empty_v2_trailer() {
    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(2, {}, {}));
    const std::size_t expected_offset = test_fixtures::kF1Size;
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->has_trailer);
    CHECK(loaded->summary.payload_toc_offset ==
          static_cast<std::int64_t>(expected_offset));
    CHECK(loaded->end_tag_offset + 4U == expected_offset);
    CHECK(loaded->trailer.present);
    CHECK(loaded->trailer.offset == expected_offset);
    CHECK(loaded->trailer.version == 2);
    CHECK(loaded->trailer.header_length == kTrailerHeaderFixedSize);
    CHECK(loaded->trailer.payloads_data_length == 0U);
    CHECK(loaded->trailer.num_payloads == 0);
    CHECK(loaded->trailer.trailer_length ==
          kTrailerHeaderFixedSize + kTrailerFooterSize);
    CHECK(loaded->trailer.entries.empty());

    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->byte_identical_to_source);
        CHECK(written->bytes == bytes);
    }
}

void test_empty_v1_trailer() {
    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(1, {}, {}));
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->has_trailer);
    CHECK(loaded->trailer.version == 1);
    CHECK(loaded->trailer.header_length == kTrailerHeaderFixedSize);
    CHECK(loaded->trailer.trailer_length ==
          kTrailerHeaderFixedSize + kTrailerFooterSize);
    CHECK(loaded->trailer.entries.empty());

    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->byte_identical_to_source);
        CHECK(written->bytes == bytes);
    }
}

void test_v1_virtualized_trailer() {
    TrailerEntry entry;
    entry.identifier = make_identifier(0x40U);
    entry.offset_in_file = -1;
    entry.compressed_size = std::numeric_limits<std::uint64_t>::max();
    entry.raw_size = kVirtualRawSize;
    entry.access_mode = 2;
    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(1, {entry}, {}));
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->trailer.version == 1);
    CHECK(loaded->trailer.header_length ==
          kTrailerHeaderFixedSize + kTrailerEntryV1Size);
    CHECK(loaded->trailer.trailer_length ==
          kTrailerHeaderFixedSize + kTrailerEntryV1Size + kTrailerFooterSize);
    CHECK(loaded->trailer.entries.size() == 1U);
    if (loaded->trailer.entries.size() == 1U) {
        const libuasset::TrailerLookupEntry& parsed = loaded->trailer.entries[0];
        CHECK(parsed.identifier == entry.identifier);
        CHECK(parsed.offset_in_file == -1);
        CHECK(parsed.compressed_size == std::numeric_limits<std::uint64_t>::max());
        CHECK(parsed.raw_size == kVirtualRawSize);
        CHECK(parsed.flags == 0U);
        CHECK(parsed.filter_flags == 0U);
        CHECK(parsed.access_mode == 2U);
    }

    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->byte_identical_to_source);
        CHECK(written->bytes == bytes);
    }
}

void test_v1_local_trailer() {
    const std::vector<std::uint8_t> raw = {'O', 'K'};
    const std::vector<std::uint8_t> buffer = build_uncompressed_buffer(raw);
    const std::vector<TrailerEntry> entries = {
        make_local_entry(0x50U, static_cast<std::uint64_t>(buffer.size()),
                         static_cast<std::uint64_t>(raw.size())),
    };
    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(1, entries, buffer));
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->trailer.version == 1);
    CHECK(loaded->trailer.header_length ==
          kTrailerHeaderFixedSize + kTrailerEntryV1Size);
    CHECK(loaded->trailer.payloads_data_length == buffer.size());
    CHECK(loaded->trailer.entries.size() == 1U);
    if (loaded->trailer.entries.size() == 1U) {
        const libuasset::TrailerLookupEntry& parsed = loaded->trailer.entries[0];
        CHECK(parsed.identifier == entries[0].identifier);
        CHECK(parsed.offset_in_file == 0);
        CHECK(parsed.compressed_size == buffer.size());
        CHECK(parsed.raw_size == raw.size());
        CHECK(parsed.flags == 0U);
        CHECK(parsed.filter_flags == 0U);
        CHECK(parsed.access_mode == 0U);
    }

    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->byte_identical_to_source);
        CHECK(written->bytes == bytes);
    }
}

void test_v2_local_trailer_and_saved_hash_coverage() {
    const std::vector<std::uint8_t> bytes =
        build_v2_local_trailer_package(test_fixtures::build_f1_package());
    const std::size_t trailer_offset = test_fixtures::kF1Size;
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->has_trailer);
    CHECK(loaded->summary.payload_toc_offset ==
          static_cast<std::int64_t>(trailer_offset));
    CHECK(loaded->trailer.offset == trailer_offset);
    CHECK(loaded->trailer.version == 2);
    CHECK(loaded->trailer.header_length == kSingleEntryV2HeaderSize);
    CHECK(loaded->trailer.payloads_data_length == kLocalBufferSize);
    CHECK(loaded->trailer.num_payloads == 1);
    CHECK(loaded->trailer.trailer_length == kSingleEntryV2TrailerLength);
    CHECK(loaded->trailer.entries.size() == 1U);
    if (loaded->trailer.entries.size() == 1U) {
        const libuasset::TrailerLookupEntry& parsed = loaded->trailer.entries[0];
        CHECK(parsed.identifier == make_identifier(0x10U));
        CHECK(parsed.offset_in_file == 0);
        CHECK(parsed.compressed_size == kLocalBufferSize);
        CHECK(parsed.raw_size == kLocalRawSize);
        CHECK(parsed.flags == 0U);
        CHECK(parsed.filter_flags == 1U);
        CHECK(parsed.access_mode == 0U);
    }
    CHECK(loaded->saved_hash_verified);

    // Stored hash covers [0, PayloadTocOffset) with the hash field zeroed.
    std::vector<std::uint8_t> hash_input(bytes.begin(),
                                         bytes.begin() +
                                             static_cast<std::ptrdiff_t>(trailer_offset));
    for (std::size_t index = kSavedHashOffset; index < kHashFieldEndOffset; ++index) {
        hash_input[index] = 0;
    }
    const std::array<std::uint8_t, kSavedHashSize> expected_hash = libuasset::blake3_20(
        std::span<const std::uint8_t>(hash_input.data(), hash_input.size()));
    for (std::size_t index = 0; index < kSavedHashSize; ++index) {
        CHECK(bytes[kSavedHashOffset + index] == expected_hash[index]);
    }

    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->byte_identical_to_source);
        CHECK(written->bytes == bytes);
    }

    // Changing trailer payload bytes must not invalidate SavedHash.
    std::vector<std::uint8_t> trailer_changed = bytes;
    const std::size_t payload_data_offset =
        trailer_offset + kSingleEntryV2HeaderSize;
    trailer_changed[payload_data_offset + kLastLocalPayloadByteOffset] =
        static_cast<std::uint8_t>(
            trailer_changed[payload_data_offset + kLastLocalPayloadByteOffset] ^
            kStoredHashCoverageMask);
    libuasset::ValueResult<libuasset::Package> trailer_reloaded =
        load_package(trailer_changed, true);
    CHECK(trailer_reloaded.has_value());
    if (trailer_reloaded) {
        CHECK(trailer_reloaded->saved_hash_verified);
    }

    // Changing bytes inside [0, PayloadTocOffset) must invalidate SavedHash.
    std::vector<std::uint8_t> package_changed = bytes;
    package_changed[test_fixtures::kF1PayloadOffset] =
        static_cast<std::uint8_t>(package_changed[test_fixtures::kF1PayloadOffset] ^
                                  kStoredHashCoverageMask);
    libuasset::ValueResult<libuasset::Package> package_reloaded =
        load_package(package_changed, true);
    CHECK(!package_reloaded.has_value());
    if (!package_reloaded) {
        CHECK(package_reloaded.error().category == libuasset::ErrorCategory::hash_mismatch);
    }
}

void test_payload_shifted_trailer_rewrite() {
    const std::vector<std::uint8_t> original =
        build_v2_local_trailer_package(test_fixtures::build_f6_base_package());
    const std::size_t old_trailer_offset = test_fixtures::kF6Size;
    libuasset::ValueResult<libuasset::Package> loaded = load_package(original, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    const std::vector<std::uint8_t> new_payload =
        test_fixtures::build_f6_payload_hello();
    const libuasset::Status mutation =
        loaded->set_export_payload(0, new_payload, 0, kF6ScriptSerializationEnd);
    CHECK(mutation.has_value());
    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, options);
    CHECK(written.has_value());
    if (!written) {
        return;
    }
    CHECK(!written->byte_identical_to_source);
    CHECK(written->bytes.size() == original.size() + kPayloadGrowth);
    const std::size_t new_trailer_offset = old_trailer_offset + kPayloadGrowth;
    CHECK(written->bytes.size() > new_trailer_offset);
    CHECK(read_u32(written->bytes, new_trailer_offset - kEndTagSize) == kPackageTag);
    const std::vector<std::uint8_t> expected_trailer(
        original.begin() + static_cast<std::ptrdiff_t>(old_trailer_offset),
        original.end());
    const std::vector<std::uint8_t> shifted_trailer(
        written->bytes.begin() + static_cast<std::ptrdiff_t>(new_trailer_offset),
        written->bytes.end());
    CHECK(shifted_trailer == expected_trailer);

    libuasset::ValueResult<libuasset::Package> reopened =
        load_package(written->bytes, true);
    CHECK(reopened.has_value());
    if (!reopened) {
        return;
    }
    CHECK(reopened->has_trailer);
    CHECK(reopened->summary.payload_toc_offset ==
          static_cast<std::int64_t>(new_trailer_offset));
    CHECK(reopened->trailer.offset == new_trailer_offset);
    CHECK(reopened->trailer.entries.size() == 1U);
    if (reopened->trailer.entries.size() == 1U) {
        CHECK(reopened->trailer.entries[0].offset_in_file == 0);
        CHECK(reopened->trailer.entries[0].compressed_size == kLocalBufferSize);
        CHECK(reopened->trailer.entries[0].access_mode == 0U);
    }
    std::span<const std::uint8_t> obtained_payload;
    CHECK(reopened->get_export_payload(0, obtained_payload));
    CHECK(obtained_payload.size() == new_payload.size());

    // SavedHash is recomputed over the shifted package prefix only.
    std::vector<std::uint8_t> hash_input(
        written->bytes.begin(),
        written->bytes.begin() + static_cast<std::ptrdiff_t>(new_trailer_offset));
    for (std::size_t index = kSavedHashOffset; index < kHashFieldEndOffset; ++index) {
        hash_input[index] = 0;
    }
    const std::array<std::uint8_t, kSavedHashSize> expected_hash = libuasset::blake3_20(
        std::span<const std::uint8_t>(hash_input.data(), hash_input.size()));
    for (std::size_t index = 0; index < kSavedHashSize; ++index) {
        CHECK(written->bytes[kSavedHashOffset + index] == expected_hash[index]);
    }

    // Flipping a shifted trailer byte still verifies because trailer is excluded.
    std::vector<std::uint8_t> trailer_changed = written->bytes;
    const std::size_t last_payload_byte =
        new_trailer_offset + kSingleEntryV2HeaderSize + kLastLocalPayloadByteOffset;
    trailer_changed[last_payload_byte] =
        static_cast<std::uint8_t>(trailer_changed[last_payload_byte] ^
                                  kStoredHashCoverageMask);
    libuasset::ValueResult<libuasset::Package> trailer_reloaded =
        load_package(trailer_changed, true);
    CHECK(trailer_reloaded.has_value());
}

void test_two_non_overlapping_local_payloads() {
    const std::vector<std::uint8_t> raw_a = {'A'};
    const std::vector<std::uint8_t> raw_b = {'B', 'C'};
    const std::vector<std::uint8_t> buffer_a = build_uncompressed_buffer(raw_a);
    const std::vector<std::uint8_t> buffer_b = build_uncompressed_buffer(raw_b);
    std::vector<std::uint8_t> payloads = buffer_a;
    payloads.insert(payloads.end(), buffer_b.begin(), buffer_b.end());
    TrailerEntry entry_a = make_local_entry(0x20U, static_cast<std::uint64_t>(buffer_a.size()),
                                            static_cast<std::uint64_t>(raw_a.size()));
    entry_a.offset_in_file = 0;
    entry_a.filter_flags = 0;
    TrailerEntry entry_b = make_local_entry(
        0x60U, static_cast<std::uint64_t>(buffer_b.size()),
        static_cast<std::uint64_t>(raw_b.size()));
    entry_b.offset_in_file = static_cast<std::int64_t>(buffer_a.size());
    entry_b.filter_flags = 0;
    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(2, {entry_a, entry_b}, payloads));
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->trailer.entries.size() == 2U);
    if (loaded->trailer.entries.size() == 2U) {
        CHECK(loaded->trailer.entries[0].offset_in_file == 0);
        CHECK(loaded->trailer.entries[0].compressed_size == buffer_a.size());
        CHECK(loaded->trailer.entries[1].offset_in_file ==
              static_cast<std::int64_t>(buffer_a.size()));
        CHECK(loaded->trailer.entries[1].compressed_size == buffer_b.size());
    }
}

void test_overlapping_local_payloads_rejected() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = build_uncompressed_buffer(raw);
    TrailerEntry first = make_local_entry(
        0x70U, static_cast<std::uint64_t>(buffer.size()),
        static_cast<std::uint64_t>(raw.size()));
    TrailerEntry second = first;
    second.identifier = make_identifier(0x80U);
    second.offset_in_file = 0;
    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(2, {first, second}, buffer));
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, false);
    CHECK(!loaded.has_value());
    if (!loaded) {
        CHECK(loaded.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void expect_trailer_load_failure(const std::vector<std::uint8_t>& bytes,
                                 const char* label) {
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, false);
    if (loaded.has_value()) {
        std::cerr << "FAIL trailer negative case unexpectedly loaded: " << label << "\n";
        ++GFailures;
    }
}

void test_trailer_negative_cases() {
    const std::vector<std::uint8_t> valid =
        build_v2_local_trailer_package(test_fixtures::build_f1_package());
    const std::size_t trailer_offset = test_fixtures::kF1Size;
    const std::size_t footer_offset = valid.size() - kTrailerFooterSize;

    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u64(bytes, footer_offset, 0x1122334455667788ULL);
        expect_trailer_load_failure(bytes, "bad footer magic");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u32(bytes, valid.size() - kEndTagSize, 0xDEADBEEFU);
        expect_trailer_load_failure(bytes, "bad footer package tag");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u64(bytes, footer_offset + kFooterLengthFieldOffset, 162U);
        expect_trailer_load_failure(bytes, "mismatched footer TrailerLength");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u64(bytes, trailer_offset, 0x0102030405060708ULL);
        expect_trailer_load_failure(bytes, "bad header magic");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u32(bytes, trailer_offset - kEndTagSize, 0U);
        expect_trailer_load_failure(bytes, "bad package end tag before trailer");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u32(bytes, trailer_offset + kTrailerPayloadCountFieldOffset,
                  static_cast<std::uint32_t>(-1));
        expect_trailer_load_failure(bytes, "negative NumPayloads");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        const std::int32_t oversized =
            static_cast<std::int32_t>(libuasset::ParseLimits{}.max_section_entries + 1U);
        patch_u32(bytes, trailer_offset + kTrailerPayloadCountFieldOffset,
                  static_cast<std::uint32_t>(oversized));
        expect_trailer_load_failure(bytes, "oversized NumPayloads");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u32(bytes, trailer_offset + kTrailerVersionFieldOffset, 0U);
        libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, false);
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category ==
                  libuasset::ErrorCategory::unsupported_operation);
        }
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u32(bytes, trailer_offset + kTrailerVersionFieldOffset, 3U);
        libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, false);
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category == libuasset::ErrorCategory::unsupported_version);
        }
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u32(bytes, trailer_offset + kTrailerHeaderLengthFieldOffset,
                  kTrailerHeaderFixedSize);
        expect_trailer_load_failure(bytes, "HeaderLength too small for entries");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u32(bytes, trailer_offset + kTrailerHeaderLengthFieldOffset,
                  kSingleEntryV2HeaderSize + 1U);
        expect_trailer_load_failure(bytes, "header arithmetic does not equal TrailerLength");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        bytes[trailer_offset + kTrailerHeaderFixedSize + kTrailerEntryAccessModeV2Offset] = 3U;
        expect_trailer_load_failure(bytes, "invalid AccessMode");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u64(bytes,
                  trailer_offset + kTrailerHeaderFixedSize +
                      kTrailerEntryOffsetFieldOffset,
                  kLocalBufferSize);
        expect_trailer_load_failure(bytes, "local payload offset at payload region end");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u64(bytes,
                  trailer_offset + kTrailerHeaderFixedSize +
                      kTrailerEntryOffsetFieldOffset,
                  std::numeric_limits<std::uint64_t>::max());
        expect_trailer_load_failure(bytes, "negative local payload offset");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        patch_u64(bytes,
                  trailer_offset + kTrailerHeaderFixedSize +
                      kTrailerEntryCompressedSizeFieldOffset,
                  kLocalBufferSize + 1U);
        expect_trailer_load_failure(bytes, "local payload compressed size overflow");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        const std::size_t payload_data_offset =
            trailer_offset + kSingleEntryV2HeaderSize;
        bytes[payload_data_offset] = 0U;
        bytes[payload_data_offset + 1U] = 0U;
        bytes[payload_data_offset + 2U] = 0U;
        bytes[payload_data_offset + 3U] = 0U;
        expect_trailer_load_failure(bytes, "bad local payload header magic");
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        const std::size_t total_compressed_offset =
            trailer_offset + kSingleEntryV2HeaderSize +
            kPayloadTotalCompressedSizeFieldOffset;
        bytes[total_compressed_offset + kBigEndianU64LastByteOffset] =
            static_cast<std::uint8_t>(kLocalBufferSize - 1U);
        expect_trailer_load_failure(bytes, "local payload TotalCompressedSize mismatch");
    }
    {
        // PayloadTocOffset pointing beyond the file is rejected by summary validation.
        std::vector<std::uint8_t> bytes = valid;
        patch_u64(bytes, kPayloadTocFieldOffset,
                  static_cast<std::uint64_t>(valid.size() + 1U));
        expect_trailer_load_failure(bytes, "PayloadTocOffset beyond file");
    }
}

} // namespace

int main() {
    test_empty_v2_trailer();
    test_empty_v1_trailer();
    test_v1_virtualized_trailer();
    test_v1_local_trailer();
    test_v2_local_trailer_and_saved_hash_coverage();
    test_payload_shifted_trailer_rewrite();
    test_two_non_overlapping_local_payloads();
    test_overlapping_local_payloads_rejected();
    test_trailer_negative_cases();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.trailer\n";
        return 0;
    }
    std::cerr << GFailures << " trailer check(s) failed\n";
    return 1;
}
