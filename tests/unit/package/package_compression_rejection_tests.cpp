// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/compressed_buffer.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/package/golden_packages.h"
#include "support/package/trailer_fixtures.h"

namespace {

int GFailures = 0;

constexpr std::uint8_t GUnchangedByte = 0x5AU;
constexpr std::uint32_t GUnchangedWord = 0x5A5A5A5AU;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    if (swapped) {
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(
                static_cast<std::uint8_t>((value >> static_cast<unsigned>(shift)) & 0xFFU));
        }
    } else {
        for (unsigned shift = 0U; shift < 64U; shift += 8U) {
            out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped) {
    append_u64(out, static_cast<std::uint64_t>(value), swapped);
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0U);
}

constexpr std::size_t GCompressedBufferHeaderBytes = 64U;
constexpr std::size_t GCompressedCrcCoverOffset = 8U;
constexpr std::size_t GCompressedCrcCoverBytes = 56U;
constexpr std::size_t GCompressedCrcOffset = 4U;
constexpr std::size_t GCompressedRawHashOffset = 32U;

std::uint32_t test_fcompressed_crc(const std::uint8_t* data, std::size_t size) {
    constexpr std::uint32_t GInitial = 0xFFFFFFFFU;
    constexpr std::uint32_t GPolynomial = 0x04C11DB7U;
    constexpr std::uint32_t GTopBit = 0x80000000U;
    constexpr unsigned GBitsPerByte = 8U;
    std::uint32_t crc = GInitial;
    for (std::size_t index = 0U; index < size; ++index) {
        crc ^= static_cast<std::uint32_t>(data[index]) << 24U;
        for (unsigned bit = 0U; bit < GBitsPerByte; ++bit) {
            crc = (crc & GTopBit) != 0U ? (crc << 1U) ^ GPolynomial : (crc << 1U);
        }
    }
    return crc;
}

void write_be32_at(std::vector<std::uint8_t>& out, std::size_t offset, std::uint32_t value) {
    out[offset] = static_cast<std::uint8_t>((value >> 24U) & 0xFFU);
    out[offset + 1U] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    out[offset + 2U] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    out[offset + 3U] = static_cast<std::uint8_t>(value & 0xFFU);
}

std::vector<std::uint8_t> build_compressed_header(std::uint8_t method, std::uint32_t block_count,
                                                  std::uint64_t raw_size,
                                                  std::uint64_t compressed_size) {
    std::vector<std::uint8_t> header;
    header.reserve(GCompressedBufferHeaderBytes);
    append_u32(header, 0xB7756362U, true);
    append_u32(header, 0U, true);
    header.push_back(method);
    header.push_back(0U);
    header.push_back(0U);
    header.push_back(0U);
    append_u32(header, block_count, true);
    append_u64(header, raw_size, true);
    append_u64(header, compressed_size, true);
    append_zeros(header, 32U);
    const std::uint32_t crc =
        test_fcompressed_crc(header.data() + GCompressedCrcCoverOffset, GCompressedCrcCoverBytes);
    write_be32_at(header, GCompressedCrcOffset, crc);
    return header;
}

struct SummaryPrefix {
    std::vector<std::uint8_t> bytes;
    std::size_t compression_flags_offset = 0U;
    std::size_t compressed_chunks_count_offset = 0U;
};

SummaryPrefix build_summary_prefix(bool swapped, std::uint32_t compression_flags,
                                   std::int32_t compressed_chunk_count) {
    SummaryPrefix result;
    std::vector<std::uint8_t>& out = result.bytes;
    append_u32(out, 0x9E2A83C1U, swapped); // PackageFileTag
    append_i32(out, -9, swapped);          // LegacyFileVersion
    append_i32(out, 864, swapped);         // LegacyUE3Version
    append_i32(out, 522, swapped);         // FileVersionUE4
    append_i32(out, 1018, swapped);        // FileVersionUE5
    append_i32(out, 0, swapped);           // FileVersionLicenseeUE
    append_zeros(out, 20U);                // SavedHash
    append_i32(out, 4096, swapped);        // TotalHeaderSize
    append_i32(out, 0, swapped);           // CustomVersions.Count
    append_i32(out, 0, swapped);           // PackageName empty FString
    append_u32(out, 0U, swapped);          // PackageFlags
    append_i32(out, 0, swapped);           // NameCount
    append_i32(out, 0, swapped);           // NameOffset
    append_i32(out, 0, swapped);           // SoftObjectPathsCount
    append_i32(out, 0, swapped);           // SoftObjectPathsOffset
    append_i32(out, 0, swapped);           // LocalizationId empty FString
    append_i32(out, 0, swapped);           // GatherableTextDataCount
    append_i32(out, 0, swapped);           // GatherableTextDataOffset
    append_i32(out, 0, swapped);           // ExportCount
    append_i32(out, 0, swapped);           // ExportOffset
    append_i32(out, 0, swapped);           // ImportCount
    append_i32(out, 0, swapped);           // ImportOffset
    for (int field = 0; field < 4; ++field) {
        append_i32(out, 0, swapped); // cell counts/offsets
    }
    append_i32(out, 0, swapped); // MetaDataOffset
    append_i32(out, 0, swapped); // DependsOffset
    append_i32(out, 0, swapped); // SoftPackageReferencesCount
    append_i32(out, 0, swapped); // SoftPackageReferencesOffset
    append_i32(out, 0, swapped); // SearchableNamesOffset
    append_i32(out, 0, swapped); // ThumbnailTableOffset
    append_i32(out, 0, swapped); // ImportTypeHierarchiesCount
    append_i32(out, 0, swapped); // ImportTypeHierarchiesOffset
    append_zeros(out, 16U);      // PersistentGuid
    append_i32(out, 0, swapped); // GenerationCount
    append_zeros(out, 28U);      // SavedBy + Compatible empty engine versions
    result.compression_flags_offset = out.size();
    append_u32(out, compression_flags, swapped);
    result.compressed_chunks_count_offset = out.size();
    append_i32(out, compressed_chunk_count, swapped);
    append_zeros(out, 32U);
    return result;
}

void check_summary_rejection(bool swapped, bool flags_case) {
    const SummaryPrefix built =
        flags_case ? build_summary_prefix(swapped, 7U, 0) : build_summary_prefix(swapped, 0U, 1);
    for (const bool padded : {false, true}) {
        SummaryPrefix prefix = built;
        if (padded && prefix.bytes.size() < 4096U) {
            prefix.bytes.resize(4096U, 0U);
        }
        uasset_error error = {};
        CHECK(uasset_package_open_memory(prefix.bytes.data(), prefix.bytes.size(), nullptr,
                                         &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_COMPRESSION);
        CHECK(std::string(error.category) == "unsupported-compression");
        CHECK(std::string(error.section) == "summary");
        CHECK(error.has_offset == 1U);
        CHECK(error.no_output == 1U);
        if (flags_case) {
            CHECK(error.offset == prefix.compression_flags_offset);
            CHECK(std::string(error.path) == "summary.CompressionFlags");
            CHECK(std::string(error.limit) == "required=0");
            CHECK(std::string(error.message).find("0x00000007") != std::string::npos);
        } else {
            CHECK(error.offset == prefix.compressed_chunks_count_offset);
            CHECK(std::string(error.path) == "summary.CompressedChunks");
            CHECK(std::string(error.limit) == "count=0");
            CHECK(std::string(error.message).find("count 1") != std::string::npos);
        }
        CHECK(std::string(error.message).find("<memory>:") != std::string::npos);
        CHECK(std::string(error.message).find("no output or partial modification was produced") !=
              std::string::npos);
    }
}

void build_bulk_record(bool swapped, std::uint32_t flags, std::vector<std::uint8_t>& out) {
    append_u32(out, flags, swapped);
    append_i32(out, 2, swapped);  // ElementCount
    append_i32(out, 4, swapped);  // SizeOnDisk
    append_i64(out, 20, swapped); // Offset
}

void check_bulk_record_rejection(bool swapped) {
    std::vector<std::uint8_t> bytes;
    build_bulk_record(
        swapped, UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD | UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB,
        bytes);
    uasset_bulk_record_info record;
    std::memset(&record, 0x5A, sizeof(record));
    std::size_t consumed = 99U;
    CHECK(uasset_bulk_record_decode(swapped ? 1U : 0U, bytes.data(), bytes.size(), &record,
                                    &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == bytes.size());
    CHECK(record.is_compressed == 1U && record.placement == UASSET_BULK_PLACEMENT_INLINE);

    uasset_error error = {};
    CHECK(uasset_bulk_record_validate_payload_support(&record, &error) ==
          UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    CHECK(std::string(error.category) == "unsupported-compression");
    CHECK(std::string(error.section) == "bulk-data");
    CHECK(std::string(error.path) == "BulkRecord.Flags");
    CHECK(std::string(error.limit) == "SerializeCompressedZLIB=0");
    CHECK(error.no_output == 1U);
    CHECK(std::string(error.message).find("SerializeCompressedZLIB") != std::string::npos);

    record.flags = 0U;
    record.is_compressed = 1U;
    error = uasset_error{};
    CHECK(uasset_bulk_record_validate_payload_support(&record, &error) ==
          UASSET_ERROR_UNSUPPORTED_COMPRESSION);

    record.flags =
        UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD | UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    record.is_compressed = 0U;
    error = uasset_error{};
    CHECK(uasset_bulk_record_validate_placement_support(&record, &error) ==
          UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    CHECK(std::string(error.category) == "unsupported-compression");
    CHECK(std::string(error.section) == "bulk-editor");
    CHECK(std::string(error.path) == "BulkRecord.Flags");
    CHECK(std::string(error.limit) == "SerializeCompressedZLIB=0");
    CHECK(error.no_output == 1U);

    const std::uint32_t placement_flags[] = {
        UASSET_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE,
        UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD | UASSET_BULK_FLAG_MEMORY_MAPPED_PAYLOAD,
        UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD | UASSET_BULK_FLAG_DUPLICATE_NON_OPTIONAL_PAYLOAD,
        UASSET_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD};
    const uasset_status placement_status[] = {
        UASSET_ERROR_UNSUPPORTED_SEGMENT, UASSET_ERROR_UNSUPPORTED_COOKED,
        UASSET_ERROR_UNSUPPORTED_OPERATION, UASSET_ERROR_UNSUPPORTED_OPERATION};
    for (std::size_t index = 0U; index < 4U; ++index) {
        record.flags = placement_flags[index];
        error = uasset_error{};
        CHECK(uasset_bulk_record_validate_placement_support(&record, &error) ==
              placement_status[index]);
        CHECK(std::string(error.section) == "bulk-editor");
        CHECK(std::string(error.path) == "BulkRecord.Flags");
        CHECK(error.limit[0] != '\0' && error.no_output == 1U);
    }
}

void check_bulk_framing_rejection(bool swapped) {
    std::vector<std::uint8_t> bad_tag;
    append_u64(bad_tag, 0x1122334455667788ULL, swapped);
    append_u64(bad_tag, 0U, swapped);
    uasset_bulk_compressed_framing_info info;
    std::memset(&info, GUnchangedByte, sizeof(info));
    uasset_error error = {};
    CHECK(uasset_bulk_compressed_framing_decode(swapped ? 1U : 0U, bad_tag.data(), bad_tag.size(),
                                                &info, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == "bulk-data");
    CHECK(std::string(error.path) == "BulkCompressed.Header.Tag");
    CHECK(std::string(error.limit) == "PACKAGE_FILE_TAG|ARCHIVE_V2_HEADER_TAG");
    CHECK(error.has_offset == 1U && error.offset == 0U);
    CHECK(error.no_output == 1U);
    CHECK(std::string(error.message).find("header tag is not recognized") != std::string::npos);
    CHECK(info.struct_size == GUnchangedWord);

    std::vector<std::uint8_t> truncated;
    append_u64(truncated, 0x9E2A83C1ULL, swapped);
    error = uasset_error{};
    CHECK(uasset_bulk_compressed_framing_decode(swapped ? 1U : 0U, truncated.data(),
                                                truncated.size(), &info,
                                                &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.path) == "BulkCompressed.Header");
    CHECK(std::string(error.limit) == "minimum=16");
    CHECK(error.has_offset == 1U && error.offset == 8U);
    CHECK(error.no_output == 1U);
}

void check_compressed_buffer_rejection() {
    uasset_compressed_buffer_info info;
    std::memset(&info, GUnchangedByte, sizeof(info));
    std::size_t consumed = 77U;
    uasset_error error = {};
    const std::uint8_t truncated_bytes[4] = {0U, 0U, 0U, 0U};
    CHECK(uasset_compressed_buffer_decode(truncated_bytes, sizeof(truncated_bytes), &info,
                                          &consumed, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == "compressed-buffer");
    CHECK(std::string(error.path) == "CompressedBuffer.Header");
    CHECK(std::string(error.limit) == "minimum=64");
    CHECK(error.has_offset == 1U && error.offset == 0U && error.no_output == 1U);
    CHECK(consumed == 77U && info.struct_size == GUnchangedWord);

    std::vector<std::uint8_t> bad_magic = build_compressed_header(0U, 0U, 0U, 64U);
    bad_magic[0] ^= 0xFFU;
    error = uasset_error{};
    CHECK(uasset_compressed_buffer_decode(bad_magic.data(), bad_magic.size(), &info, &consumed,
                                          &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.section) == "compressed-buffer");
    CHECK(std::string(error.path) == "CompressedBuffer.Magic");
    CHECK(std::string(error.limit) == "0xB7756362");
    CHECK(error.has_offset == 1U && error.offset == 0U && error.no_output == 1U);
    CHECK(std::string(error.message).find("magic is invalid") != std::string::npos);

    std::vector<std::uint8_t> unknown_method = build_compressed_header(9U, 0U, 0U, 64U);
    error = uasset_error{};
    CHECK(uasset_compressed_buffer_decode(unknown_method.data(), unknown_method.size(), &info,
                                          &consumed,
                                          &error) == UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    CHECK(std::string(error.category) == "unsupported-compression");
    CHECK(std::string(error.section) == "compressed-buffer");
    CHECK(std::string(error.path) == "CompressedBuffer.Method");
    CHECK(std::string(error.limit) == "NONE=0|OODLE=3|LZ4=4");
    CHECK(error.has_offset == 1U && error.offset == 8U && error.no_output == 1U);
    CHECK(std::string(error.message).find("method 9 is unsupported") != std::string::npos);

    std::vector<std::uint8_t> out_of_bounds = build_compressed_header(0U, 0U, 0U, 63U);
    error = uasset_error{};
    CHECK(uasset_compressed_buffer_decode(out_of_bounds.data(), out_of_bounds.size(), &info,
                                          &consumed, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.path) == "CompressedBuffer.TotalCompressedSize");
    CHECK(std::string(error.limit) == "minimum=64|maximum=2^48|<=input-size");
    CHECK(error.has_offset == 1U && error.offset == 24U && error.no_output == 1U);

    std::vector<std::uint8_t> mismatched_none = build_compressed_header(0U, 0U, 2U, 64U);
    error = uasset_error{};
    CHECK(uasset_compressed_buffer_decode(mismatched_none.data(), mismatched_none.size(), &info,
                                          &consumed, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.path) == "CompressedBuffer.TotalCompressedSize");
    CHECK(std::string(error.limit) == "TotalRawSize+64");
    CHECK(error.has_offset == 1U && error.offset == 24U && error.no_output == 1U);

    std::vector<std::uint8_t> bad_block_table = build_compressed_header(4U, 1U, 5U, 72U);
    append_u32(bad_block_table, 3U, true);
    append_zeros(bad_block_table, 4U);
    error = uasset_error{};
    CHECK(uasset_compressed_buffer_decode(bad_block_table.data(), bad_block_table.size(), &info,
                                          &consumed, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.path) == "CompressedBuffer.BlockTable");
    CHECK(std::string(error.limit) == "sum(block-sizes)==payload-bytes");
    CHECK(error.has_offset == 1U && error.offset == GCompressedBufferHeaderBytes &&
          error.no_output == 1U);
    CHECK(std::string(error.message).find("do not cover payload data") != std::string::npos);

    std::vector<std::uint8_t> bad_crc = build_compressed_header(0U, 0U, 0U, 64U);
    bad_crc[GCompressedRawHashOffset] ^= 0xFFU;
    error = uasset_error{};
    CHECK(uasset_compressed_buffer_decode(bad_crc.data(), bad_crc.size(), &info, &consumed,
                                          &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.path) == "CompressedBuffer.Crc32");
    CHECK(std::string(error.limit) == "crc32==computed");
    CHECK(error.has_offset == 1U && error.offset == GCompressedCrcOffset && error.no_output == 1U);

    std::vector<std::uint8_t> uncompressed = build_compressed_header(0U, 0U, 3U, 67U);
    append_zeros(uncompressed, 3U);
    std::uint64_t block_offset = 99U;
    std::uint64_t block_size = 99U;
    error = uasset_error{};
    CHECK(uasset_compressed_buffer_get_block(uncompressed.data(), uncompressed.size(), 1U,
                                             &block_offset, &block_size,
                                             &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::string(error.category) == "invalid-argument");
    CHECK(std::string(error.section) == "compressed-buffer");
    CHECK(std::string(error.path) == "CompressedBuffer.BlockIndex");
    CHECK(std::string(error.limit) == "index=0");
    CHECK(error.has_offset == 0U && error.no_output == 1U);
    CHECK(block_offset == 99U && block_size == 99U);
}

void check_trailer_compressed_buffer_rejection() {
    using test_fixtures::trailer::attach_trailer;
    using test_fixtures::trailer::build_trailer;
    using test_fixtures::trailer::build_uncompressed_buffer;
    using test_fixtures::trailer::make_local_entry;
    using test_fixtures::trailer::TrailerEntry;

    const std::vector<std::uint8_t> raw_data = {'H', 'i'};
    const std::vector<std::uint8_t> payload_buffer = build_uncompressed_buffer(raw_data);
    const TrailerEntry local =
        make_local_entry(0x10U, static_cast<std::uint64_t>(payload_buffer.size()),
                         static_cast<std::uint64_t>(raw_data.size()));
    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(2, {local}, payload_buffer));
    const std::vector<std::uint8_t>::const_iterator payload_position =
        std::search(bytes.begin(), bytes.end(), payload_buffer.begin(), payload_buffer.end());
    CHECK(payload_position != bytes.end());
    if (payload_position == bytes.end()) {
        return;
    }
    const std::size_t payload_offset = static_cast<std::size_t>(payload_position - bytes.begin());

    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_compressed_buffer_info info = {};
    uasset_error error = {};
    CHECK(uasset_package_decode_trailer_compressed_buffer(package, 0U, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.method == UASSET_COMPRESSED_METHOD_NONE &&
          info.total_compressed_size == payload_buffer.size());
    uasset_package_release(package);

    uasset_open_options options = {};
    options.struct_size = sizeof(options);
    options.verify_saved_hash = 0U;

    std::vector<std::uint8_t> magic_broken = bytes;
    magic_broken[payload_offset] ^= 0xFFU;
    error = uasset_error{};
    CHECK(uasset_package_open_memory(magic_broken.data(), magic_broken.size(), &options, &error) ==
          nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == "trailer-payload");
    CHECK(error.has_offset == 1U && error.offset == payload_offset && error.no_output == 1U);
    CHECK(std::string(error.message).find("magic mismatch") != std::string::npos);

    std::vector<std::uint8_t> crc_broken = bytes;
    crc_broken[payload_offset + GCompressedRawHashOffset] ^= 0xFFU;
    package = uasset_package_open_memory(crc_broken.data(), crc_broken.size(), &options, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_compressed_buffer_info unchanged;
    std::memset(&unchanged, GUnchangedByte, sizeof(unchanged));
    error = uasset_error{};
    CHECK(uasset_package_decode_trailer_compressed_buffer(package, 0U, &unchanged, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == "compressed-buffer");
    CHECK(std::string(error.path) == "CompressedBuffer.Crc32");
    CHECK(std::string(error.limit) == "crc32==computed");
    CHECK(error.has_offset == 1U && error.offset == GCompressedCrcOffset && error.no_output == 1U);
    CHECK(unchanged.struct_size == GUnchangedWord);
    uasset_package_release(package);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        check_summary_rejection(swapped, true);
        check_summary_rejection(swapped, false);
        check_bulk_record_rejection(swapped);
        check_bulk_framing_rejection(swapped);
    }
    check_compressed_buffer_rejection();
    check_trailer_compressed_buffer_rejection();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_compression_rejection\n");
        return 0;
    }
    std::fprintf(stderr, "%d package compression rejection check(s) failed\n", GFailures);
    return 1;
}
