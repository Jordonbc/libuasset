// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_assets.h"
#include "package/bulk_data.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <vector>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace libuasset;

void put_le64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_le32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void test_compression_flag_helpers() {
    CHECK(compression_flags_valid(compression_flags::kNone));
    CHECK(compression_flags_valid(compression_flags::kZlibDeprecated |
                                  compression_flags::kBiasMemory |
                                  compression_flags::kForPackaging));
    CHECK(compression_flags_valid(0x0F0U));
    CHECK(compression_flags_valid(0xF00U));
    CHECK(!compression_flags_valid(0x1000U));
    CHECK(compression_flags_valid(0x1U | 0x800U));
    CHECK(!compression_flags_valid(0x8000U));

    CHECK(compression_format_from_deprecated_flags(0U) == CompressionFormat::none);
    CHECK(compression_format_from_deprecated_flags(compression_flags::kZlibDeprecated) ==
          CompressionFormat::zlib);
    CHECK(compression_format_from_deprecated_flags(compression_flags::kGzipDeprecated) ==
          CompressionFormat::gzip);
    CHECK(compression_format_from_deprecated_flags(compression_flags::kCustomDeprecated) ==
          CompressionFormat::oodle);

    CHECK(compression_level_bias(0U) == CompressionLevelBias::default_level);
    CHECK(compression_level_bias(compression_flags::kBiasSpeed) == CompressionLevelBias::fastest);
    CHECK(compression_level_bias(compression_flags::kBiasMemory) == CompressionLevelBias::best);

    OodleCompressor compressor = OodleCompressor::not_set;
    OodleUsage usage = OodleUsage::fast;
    oodle_compression_selection(0U, compressor, usage);
    CHECK(compressor == OodleCompressor::kraken && usage == OodleUsage::fast);
    oodle_compression_selection(compression_flags::kBiasSpeed, compressor, usage);
    CHECK(compressor == OodleCompressor::mermaid && usage == OodleUsage::hyper_fast2);
    oodle_compression_selection(compression_flags::kBiasMemory, compressor, usage);
    CHECK(compressor == OodleCompressor::kraken && usage == OodleUsage::normal);
    oodle_compression_selection(compression_flags::kForPackaging, compressor, usage);
    CHECK(compressor == OodleCompressor::kraken && usage == OodleUsage::optimal2);
    CHECK(static_cast<std::uint8_t>(OodleCompressor::selkie) == 1U);
    CHECK(static_cast<std::uint8_t>(OodleCompressor::leviathan) == 4U);

    CHECK(compression_format_from_v2_name(1U, {}) == CompressionFormat::none);
    CHECK(compression_format_from_v2_name(2U, {}) == CompressionFormat::oodle);
    CHECK(compression_format_from_v2_name(3U, {}) == CompressionFormat::zlib);
    CHECK(compression_format_from_v2_name(4U, {}) == CompressionFormat::gzip);
    CHECK(compression_format_from_v2_name(5U, {}) == CompressionFormat::lz4);
    CHECK(compression_format_from_v2_name(0U, "Zlib") == CompressionFormat::zlib);
    CHECK(compression_format_from_v2_name(0U, "PluginCodec") == CompressionFormat::custom);
    CHECK(compression_format_from_v2_name(9U, {}) == CompressionFormat::none);
    CHECK(compression_v2_name_index(CompressionFormat::zlib) == 3U);
    CHECK(compression_v2_name_index(CompressionFormat::custom) == 0U);
}

void test_legacy_stream_roundtrip() {
    const std::vector<std::uint8_t> first_chunk = {0x10U, 0x20U, 0x30U};
    const std::vector<std::uint8_t> second_chunk = {0x40U};
    const std::array<BulkCompressedChunkInput, 2> chunks = {
        BulkCompressedChunkInput{first_chunk, 4},
        BulkCompressedChunkInput{second_chunk, 2},
    };
    for (const bool swapped : {false, true}) {
        for (const BulkCompressedFormat format :
             {BulkCompressedFormat::v2, BulkCompressedFormat::legacy_v1}) {
            BulkCompressedEncodeDesc desc;
            desc.format = format;
            desc.chunk_size = 4;
            desc.chunks = chunks;
            desc.swapped = swapped;
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_bulk_compressed_stream(desc);
            CHECK(encoded.has_value());
            if (!encoded)
                continue;
            const ValueResult<BulkCompressedStreamInfo> decoded =
                decode_bulk_compressed_stream(*encoded, swapped, 6);
            CHECK(decoded.has_value());
            if (!decoded)
                continue;
            CHECK(decoded->format == format);
            CHECK(decoded->field_swapped == swapped);
            CHECK(decoded->chunk_size == 4);
            CHECK(decoded->summary_compressed_size == 4);
            CHECK(decoded->summary_uncompressed_size == 6);
            CHECK(decoded->chunks.size() == 2U);
            CHECK(decoded->chunks[0].compressed_size == 3 &&
                  decoded->chunks[0].uncompressed_size == 4);
            CHECK(decoded->chunks[1].payload_offset + 1U == encoded->size());
            CHECK(decoded->compression_format == CompressionFormat::zlib &&
                  decoded->compression_format_valid);
            CHECK(decoded->consumed == encoded->size());
            if (format == BulkCompressedFormat::v2) {
                CHECK(decoded->compressor_index == 3U && !decoded->has_custom_compressor_name);
            } else {
                CHECK(decoded->compressor_index == 0U);
            }
        }
    }
}

void test_legacy_stream_validation() {
    const std::vector<std::uint8_t> chunk_bytes = {1U, 2U, 3U};
    const std::array<BulkCompressedChunkInput, 1> chunks = {
        BulkCompressedChunkInput{chunk_bytes, 8},
    };
    BulkCompressedEncodeDesc desc;
    desc.chunk_size = 8;
    desc.chunks = chunks;
    const ValueResult<std::vector<std::uint8_t>> encoded = encode_bulk_compressed_stream(desc);
    CHECK(encoded.has_value());
    if (!encoded)
        return;
    /* v2 header: tag 8 + chunkSize 8 + index 1 + summary 16 + table 16 + payload 3. */
    CHECK(encoded->size() == 52U);

    /* Trailing bytes are rejected (end-of-stream invariant). */
    std::vector<std::uint8_t> trailing = *encoded;
    trailing.push_back(0x99U);
    CHECK(!decode_bulk_compressed_stream(trailing, false, 8));

    /* Summary compressed mismatch vs chunk table/payload rejected. */
    std::vector<std::uint8_t> bad_summary = *encoded;
    bad_summary[17] = 4U;
    CHECK(!decode_bulk_compressed_stream(bad_summary, false, 8));

    /* Chunk table compressed sum disagrees with summary. */
    std::vector<std::uint8_t> bad_table = *encoded;
    bad_table[33] = 2U;
    CHECK(!decode_bulk_compressed_stream(bad_table, false, 8));

    /* Uncompressed negative / wrong read length. */
    CHECK(!decode_bulk_compressed_stream(*encoded, false, 9));
    CHECK(decode_bulk_compressed_stream(*encoded, false, 9, true).has_value());
    CHECK(!decode_bulk_compressed_stream(*encoded, false, 7, true));

    /* Unknown tag rejected. */
    std::vector<std::uint8_t> bad_tag;
    put_le64(bad_tag, 0x12345678ULL);
    put_le64(bad_tag, 8U);
    CHECK(!decode_bulk_compressed_stream(bad_tag, false));

    /* Chunk size zero / >= INT32_MAX rejected. */
    std::vector<std::uint8_t> zero_chunk;
    put_le64(zero_chunk, 0x9E2A83C1ULL);
    put_le64(zero_chunk, 0U);
    CHECK(!decode_bulk_compressed_stream(zero_chunk, false));
    std::vector<std::uint8_t> huge_chunk;
    put_le64(huge_chunk, 0x9E2A83C1ULL);
    put_le64(huge_chunk, 0x7FFFFFFFULL);
    CHECK(!decode_bulk_compressed_stream(huge_chunk, false));

    /* v2 non-Zlib compressor mapping is structurally valid but rejected for Zlib-only loads. */
    std::vector<std::uint8_t> oodle;
    put_le64(oodle, 0x222222229E2A83C1ULL);
    put_le64(oodle, 8U);
    oodle.push_back(2U); /* Oodle */
    put_le64(oodle, 3U); /* summary compressed */
    put_le64(oodle, 8U); /* summary uncompressed */
    put_le64(oodle, 3U);
    put_le64(oodle, 8U);
    oodle.insert(oodle.end(), {1U, 2U, 3U});
    CHECK(!decode_bulk_compressed_stream(oodle, false, 8, false, true));
    const ValueResult<BulkCompressedStreamInfo> structural =
        decode_bulk_compressed_stream(oodle, false, 8, false, false);
    CHECK(structural.has_value());
    if (structural) {
        CHECK(structural->compression_format == CompressionFormat::oodle &&
              structural->compression_format_valid);
    }
    /* Unknown compressor index maps to None and is rejected. */
    std::vector<std::uint8_t> unknown_index = oodle;
    unknown_index[16] = 99U;
    CHECK(!decode_bulk_compressed_stream(unknown_index, false, 8, false, false));

    /* Custom literal "Zlib" name is accepted. */
    std::vector<std::uint8_t> custom_name;
    put_le64(custom_name, 0x222222229E2A83C1ULL);
    put_le64(custom_name, 8U);
    custom_name.push_back(0U);
    put_le32(custom_name, 5U); /* "Zlib\0" length */
    custom_name.insert(custom_name.end(), {'Z', 'l', 'i', 'b', 0U});
    put_le64(custom_name, 3U);
    put_le64(custom_name, 8U);
    put_le64(custom_name, 3U);
    put_le64(custom_name, 8U);
    custom_name.insert(custom_name.end(), {1U, 2U, 3U});
    const ValueResult<BulkCompressedStreamInfo> custom_decoded =
        decode_bulk_compressed_stream(custom_name, false, 8);
    CHECK(custom_decoded.has_value());
    if (custom_decoded) {
        CHECK(custom_decoded->has_custom_compressor_name &&
              custom_decoded->custom_compressor_name == "Zlib");
    }

    /* Encoder rejects mismatched chunk split. */
    const std::array<BulkCompressedChunkInput, 2> bad_chunks = {
        BulkCompressedChunkInput{chunk_bytes, 3},
        BulkCompressedChunkInput{chunk_bytes, 3},
    };
    BulkCompressedEncodeDesc bad_desc;
    bad_desc.chunk_size = 4;
    bad_desc.chunks = bad_chunks;
    CHECK(!encode_bulk_compressed_stream(bad_desc));
    BulkCompressedEncodeDesc zero_size;
    zero_size.chunk_size = 0;
    zero_size.chunks = chunks;
    CHECK(!encode_bulk_compressed_stream(zero_size));
}

void test_uncooked_flag_preservation() {
    using namespace bulk_flags;
    std::uint32_t normalized = 0U;
    const std::uint32_t stored = kSerializeCompressedZLIB | kForceSingleElementSerialization |
                                 kForceInlinePayload | kPayloadAtEndOfFile;
    CHECK(normalize_uncooked_bulk_flags(stored, BulkPlacement::inline_payload, normalized)
              .has_value());
    CHECK((normalized & kSerializeCompressedZLIB) != 0U);
    CHECK((normalized & kForceInlinePayload) != 0U);
    CHECK((normalized & kForceSingleElementSerialization) == 0U);
    CHECK((normalized & kPayloadAtEndOfFile) == 0U);

    const std::array<std::uint8_t, 2> chunk_bytes{1U, 2U};
    const std::array<BulkCompressedChunkInput, 1> chunks = {
        BulkCompressedChunkInput{chunk_bytes, 4},
    };
    BulkCompressedEncodeDesc desc;
    desc.chunk_size = 8;
    desc.chunks = chunks;
    const ValueResult<std::vector<std::uint8_t>> stream = encode_bulk_compressed_stream(desc);
    CHECK(stream.has_value());
    if (!stream)
        return;

    BulkRecordInfo record;
    record.flags = stored;
    record.element_count = 1;
    record.size_on_disk = static_cast<std::int64_t>(stream->size());
    record.offset = 0;
    const ValueResult<std::vector<std::uint8_t>> encoded =
        encode_uncooked_bulk_record(record, BulkPlacement::inline_payload, *stream, false);
    CHECK(encoded.has_value());
    if (encoded) {
        BulkRecordInfo decoded;
        const ValueResult<std::size_t> consumed = decode_bulk_record(*encoded, false, decoded);
        CHECK(consumed.has_value() && *consumed == 20U);
        CHECK(decoded.is_compressed && (decoded.flags & kSerializeCompressedZLIB) != 0U);
        CHECK(encoded->size() == 20U + stream->size());
        CHECK(std::equal(encoded->begin() + 20, encoded->end(), stream->begin()));
    }

    /* Raw payload bytes with the compressed flag are rejected. */
    const std::array<std::uint8_t, 3> raw_payload{1U, 2U, 3U};
    record.size_on_disk = 3;
    const ValueResult<std::vector<std::uint8_t>> rejected =
        encode_uncooked_bulk_record(record, BulkPlacement::inline_payload, raw_payload, false);
    CHECK(!rejected.has_value());
    if (!rejected) {
        CHECK(rejected.error().category == ErrorCategory::malformed_structure);
    }
    /* End-of-package record-only emission preserves the flag metadata. */
    record.size_on_disk = 3;
    const ValueResult<std::vector<std::uint8_t>> record_only = encode_uncooked_bulk_record(
        record, BulkPlacement::end_of_package, std::span<const std::uint8_t>(), false);
    CHECK(record_only.has_value() && record_only->size() == 20U);
    if (record_only) {
        BulkRecordInfo decoded;
        CHECK(decode_bulk_record(*record_only, false, decoded).has_value());
        CHECK(decoded.is_compressed && (decoded.flags & kPayloadAtEndOfFile) != 0U);
    }
}

void test_format_container() {
    FormatContainerWriteEntry entry;
    entry.format_name = NameRef{1, 0};
    entry.record.flags = bulk_flags::kForceInlinePayload;
    entry.record.element_count = 1;
    entry.record.size_on_disk = 3;
    entry.record.offset = 0;
    const std::array<std::uint8_t, 3> payload{9U, 8U, 7U};
    entry.inline_payload = payload;
    FormatContainerWriteEntry second;
    second.format_name = NameRef{2, 0};
    second.record.flags = bulk_flags::kPayloadAtEndOfFile;
    second.record.element_count = 0;
    second.record.size_on_disk = 0;
    second.record.offset = 0;
    const std::array<FormatContainerWriteEntry, 2> entries = {entry, second};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_format_container(swapped, entries);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        const ValueResult<FormatContainerInfo> decoded = decode_format_container(*encoded, swapped);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->entries.size() == 2U);
        CHECK(decoded->entries[0].format_name == (NameRef{1, 0}));
        CHECK(decoded->entries[0].record.size_on_disk == 3);
        CHECK(decoded->entries[0].inline_payload_size == 3U);
        CHECK(decoded->entries[1].format_name == (NameRef{2, 0}));
        CHECK(decoded->entries[1].inline_payload_size == 0U);
        CHECK(decoded->consumed == encoded->size());
    }
    const std::vector<std::uint8_t> negative = {0xFFU, 0xFFU, 0xFFU, 0xFFU};
    CHECK(!decode_format_container(negative, false));
    const std::vector<std::uint8_t> truncated = {1U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    CHECK(!decode_format_container(truncated, false));
}

} // namespace

int main() {
    test_compression_flag_helpers();
    test_legacy_stream_roundtrip();
    test_legacy_stream_validation();
    test_uncooked_flag_preservation();
    test_format_container();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.compression_framing\n";
        return 0;
    }
    std::cerr << GFailures << " failure(s)\n";
    return 1;
}
