// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include "core/blake3.h"
#include "format/compressed_buffer.h"
#include "package/package.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"
#include "support/package/trailer_fixtures.h"

namespace {

int GFailures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using test_fixtures::trailer::attach_trailer;
using test_fixtures::trailer::build_trailer;
using test_fixtures::trailer::build_uncompressed_buffer;
using test_fixtures::trailer::make_local_entry;
using test_fixtures::trailer::TrailerEntry;

constexpr std::size_t kHeaderBytes = libuasset::kCompressedBufferHeaderBytes;
constexpr std::size_t kCrcOffset = 4U;
constexpr std::size_t kCrcCoveredOffset = 8U;
constexpr std::size_t kMethodOffset = 8U;
constexpr std::size_t kBlockTableOffset = 64U;
constexpr std::size_t kSingleEntryV2HeaderSize =
    test_fixtures::trailer::kTrailerHeaderFixedSize + test_fixtures::trailer::kTrailerEntryV2Size;
constexpr std::size_t kPayloadFileOffset = test_fixtures::kF1Size + kSingleEntryV2HeaderSize;
constexpr std::uint8_t kMethodOodle = 3U;
constexpr std::uint8_t kMethodLz4 = 4U;

void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (24U - shift)) & 0xFFU));
    }
}
void append_be64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (56U - shift)) & 0xFFU));
    }
}
void write_be32(std::vector<std::uint8_t>& out, std::size_t offset, std::uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        out[offset + index] = static_cast<std::uint8_t>((value >> (24U - 8U * index)) & 0xFFU);
    }
}
void reseal_crc(std::vector<std::uint8_t>& buffer, std::size_t metadata_bytes) {
    const std::uint32_t crc = libuasset::compute_crc32_fcompressed(std::span<const std::uint8_t>(
        buffer.data() + kCrcCoveredOffset, (kHeaderBytes - kCrcCoveredOffset) + metadata_bytes));
    write_be32(buffer, kCrcOffset, crc);
}

std::vector<std::uint8_t> build_compressed(std::uint8_t method,
                                           const std::vector<std::uint32_t>& blocks,
                                           const std::vector<std::uint8_t>& data,
                                           std::uint64_t raw_size) {
    std::vector<std::uint8_t> out;
    append_be32(out, libuasset::kCompressedBufferMagic);
    append_be32(out, 0U);
    out.push_back(method);
    out.push_back(0U);
    out.push_back(0U);
    out.push_back(0U);
    append_be32(out, static_cast<std::uint32_t>(blocks.size()));
    append_be64(out, raw_size);
    append_be64(out, static_cast<std::uint64_t>(kHeaderBytes + blocks.size() * 4U + data.size()));
    const std::array<std::uint8_t, 32> hash =
        libuasset::blake3_32(std::span<const std::uint8_t>(data.data(), data.size()));
    for (const std::uint8_t byte : hash) {
        out.push_back(byte);
    }
    for (const std::uint32_t size : blocks) {
        append_be32(out, size);
    }
    out.insert(out.end(), data.begin(), data.end());
    reseal_crc(out, blocks.size() * 4U);
    return out;
}

libuasset::ValueResult<libuasset::Package> load_package(const std::vector<std::uint8_t>& bytes) {
    libuasset::OpenOptions options;
    options.verify_saved_hash = true;
    return libuasset::load_package_from_memory(bytes, options);
}

std::vector<std::uint8_t> build_package(const std::vector<std::uint8_t>& payload,
                                        const TrailerEntry& entry) {
    return attach_trailer(test_fixtures::build_f1_package(), build_trailer(2, {entry}, payload));
}

void expect_rejected(const std::vector<std::uint8_t>& payload, const TrailerEntry& entry,
                     libuasset::ErrorCategory category, const char* section, const char* path,
                     const char* message_part) {
    const std::vector<std::uint8_t> bytes = build_package(payload, entry);
    const libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes);
    CHECK(!loaded.has_value());
    if (loaded) {
        return;
    }
    const libuasset::Error& error = loaded.error();
    CHECK(error.category == category);
    CHECK(error.section == section);
    CHECK(error.path == path);
    CHECK(error.message.find(message_part) != std::string::npos);
    CHECK(error.has_offset && error.offset == kPayloadFileOffset);
}

void test_valid_payloads() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> uncompressed = build_uncompressed_buffer(raw);
    const libuasset::ValueResult<libuasset::Package> loaded = load_package(
        build_package(uncompressed, make_local_entry(0x10U, uncompressed.size(), raw.size())));
    CHECK(loaded.has_value());
    if (loaded) {
        CHECK(loaded->trailer.entries.size() == 1U);
        if (!loaded->trailer.entries.empty()) {
            CHECK(loaded->trailer.entries[0].compressed_size == uncompressed.size());
            CHECK(loaded->trailer.entries[0].raw_size == raw.size());
        }
    }

    for (const std::uint8_t method : {kMethodOodle, kMethodLz4}) {
        const std::vector<std::uint8_t> compressed = build_compressed(method, {1U, 1U}, raw, 4U);
        const libuasset::ValueResult<libuasset::Package> accepted =
            load_package(build_package(compressed, make_local_entry(0x20U, compressed.size(), 4U)));
        CHECK(accepted.has_value());
        if (accepted && !accepted->trailer.entries.empty()) {
            CHECK(accepted->trailer.entries[0].compressed_size == compressed.size());
            CHECK(accepted->trailer.entries[0].raw_size == 4U);
        }
    }
}

void test_payload_rejections() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> uncompressed = build_uncompressed_buffer(raw);

    TrailerEntry raw_mismatch = make_local_entry(0x30U, uncompressed.size(), raw.size() + 1U);
    expect_rejected(uncompressed, raw_mismatch, libuasset::ErrorCategory::malformed_structure,
                    "trailer-payload", "", "TotalRawSize");

    {
        std::vector<std::uint8_t> bad_crc = uncompressed;
        bad_crc[kHeaderBytes - 1U] ^= 0x01U;
        expect_rejected(bad_crc, make_local_entry(0x40U, bad_crc.size(), raw.size()),
                        libuasset::ErrorCategory::malformed_structure, "trailer-payload",
                        "CompressedBuffer.Crc32", "CRC-32");
    }
    {
        std::vector<std::uint8_t> unknown_method = build_uncompressed_buffer(raw);
        unknown_method[kMethodOffset] = 9U;
        reseal_crc(unknown_method, 0U);
        expect_rejected(unknown_method, make_local_entry(0x50U, unknown_method.size(), raw.size()),
                        libuasset::ErrorCategory::unsupported_compression, "trailer-payload",
                        "CompressedBuffer.Method", "unsupported");
    }
    {
        std::vector<std::uint8_t> bad_table =
            build_compressed(kMethodLz4, {2U, 1U}, {1U, 2U, 3U}, 5U);
        write_be32(bad_table, kBlockTableOffset, 1U);
        reseal_crc(bad_table, 8U);
        expect_rejected(bad_table, make_local_entry(0x60U, bad_table.size(), 5U),
                        libuasset::ErrorCategory::malformed_structure, "trailer-payload",
                        "CompressedBuffer.BlockTable", "block");
    }
    {
        std::vector<std::uint8_t> malformed = build_uncompressed_buffer(raw);
        write_be32(malformed, 16U, 0U);
        write_be32(malformed, 20U, 3U);
        reseal_crc(malformed, 0U);
        expect_rejected(malformed, make_local_entry(0x70U, malformed.size(), 3U),
                        libuasset::ErrorCategory::malformed_structure, "trailer-payload",
                        "CompressedBuffer.TotalCompressedSize", "sizes do not satisfy raw");
    }
}

void test_swapped_package_local_payload() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> encoded = build_uncompressed_buffer(raw);
    const TrailerEntry entry = make_local_entry(0x80U, encoded.size(), raw.size());
    std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package_swapped();
    const std::size_t empty_trailer_size = test_fixtures::trailer::kTrailerHeaderFixedSize +
                                           test_fixtures::trailer::kTrailerFooterSize;
    CHECK(bytes.size() > empty_trailer_size);
    const std::size_t trailer_offset = bytes.size() - empty_trailer_size;
    bytes.resize(trailer_offset);
    const std::vector<std::uint8_t> swapped_trailer = build_trailer(2, {entry}, encoded, true);
    bytes.insert(bytes.end(), swapped_trailer.begin(), swapped_trailer.end());
    libuasset::OpenOptions options;
    options.verify_saved_hash = false;
    const libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, options);
    CHECK(loaded.has_value());
    if (loaded && !loaded->trailer.entries.empty()) {
        CHECK(loaded->trailer.entries[0].offset_in_file == 0);
        CHECK(loaded->trailer.entries[0].compressed_size == encoded.size());
        CHECK(loaded->trailer.entries[0].raw_size == raw.size());
    }
}

} // namespace

int main() {
    test_valid_payloads();
    test_payload_rejections();
    test_swapped_package_local_payload();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.trailer_local_payload_validation\n";
        return 0;
    }
    std::cerr << GFailures << " trailer local payload validation check(s) failed\n";
    return 1;
}
