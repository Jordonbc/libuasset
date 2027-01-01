// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

static void put64(uint8_t* out, uint64_t value, int swapped) {
    for (unsigned i = 0U; i < 8U; ++i) {
        const unsigned shift = swapped ? (7U - i) * 8U : i * 8U;
        out[i] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static void test_v1_v2_roundtrip(void) {
    const uint8_t chunk0[] = {1U, 2U, 3U};
    const uint8_t chunk1[] = {4U, 5U};
    const uasset_bulk_compressed_chunk_input inputs[] = {
        {sizeof(uasset_bulk_compressed_chunk_input), chunk0, sizeof(chunk0), 8, {0, 0, 0, 0}},
        {sizeof(uasset_bulk_compressed_chunk_input), chunk1, sizeof(chunk1), 3, {0, 0, 0, 0}},
    };
    for (uint32_t format = UASSET_BULK_COMPRESSED_FORMAT_LEGACY_V1;
         format <= UASSET_BULK_COMPRESSED_FORMAT_V2; ++format) {
        for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
            uasset_bulk_compressed_encode_desc desc;
            memset(&desc, 0, sizeof(desc));
            desc.struct_size = sizeof(desc);
            desc.format = format;
            desc.chunk_size = 8;
            desc.swapped = swapped;
            desc.chunk_count = 2U;
            desc.chunks = inputs;
            size_t size = 0U;
            CHECK(uasset_bulk_compressed_stream_encode(&desc, NULL, 0U, &size, NULL) == UASSET_OK);
            CHECK(size == (format == UASSET_BULK_COMPRESSED_FORMAT_V2 ? 70U : 69U));
            uint8_t bytes[128] = {0};
            size_t written = 0U;
            CHECK(uasset_bulk_compressed_stream_encode(&desc, bytes, sizeof(bytes), &written,
                                                       NULL) == UASSET_OK);
            CHECK(written == size);
            CHECK(uasset_bulk_compressed_stream_encode(&desc, bytes, written - 1U, &written,
                                                       NULL) == UASSET_ERROR_INVALID_ARGUMENT);

            uasset_bulk_compressed_chunk_info chunks[2];
            memset(chunks, 0, sizeof(chunks));
            uasset_bulk_compressed_stream_info info;
            memset(&info, 0, sizeof(info));
            CHECK(uasset_bulk_compressed_stream_decode(swapped, bytes, written, 11, 0U, 1U, &info,
                                                       chunks, 2U, NULL) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.format == format);
            CHECK(info.field_swapped == swapped &&
                  info.compression_format == UASSET_BULK_COMPRESSION_FORMAT_ZLIB);
            CHECK(info.chunk_size == 8 && info.summary_compressed_size == 5 &&
                  info.summary_uncompressed_size == 11 && info.consumed == written);
            CHECK(info.compressor_index == (format == UASSET_BULK_COMPRESSED_FORMAT_V2 ? 3U : 0U));
            CHECK(info.chunk_count == 2U);
            CHECK(chunks[0].compressed_size == 3 && chunks[0].uncompressed_size == 8 &&
                  chunks[0].payload_offset == written - 5U);
            CHECK(chunks[1].compressed_size == 2 && chunks[1].uncompressed_size == 3 &&
                  chunks[1].payload_offset == written - 2U);
            CHECK(uasset_bulk_compressed_stream_decode(swapped, bytes, written, 12, 0U, 1U, &info,
                                                       chunks, 1U,
                                                       NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
            CHECK(uasset_bulk_compressed_stream_decode(swapped, bytes, written, 11, 0U, 1U, &info,
                                                       chunks, 1U,
                                                       NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

static void test_malformed_and_bounds(void) {
    uint8_t bytes[92] = {0};
    put64(bytes, 0x9E2A83C1ULL, 0);
    put64(bytes + 8, 131072ULL, 0);
    put64(bytes + 16, 1ULL, 0);
    put64(bytes + 24, 4ULL, 0);
    put64(bytes + 32, 1ULL, 0);
    put64(bytes + 40, 4ULL, 0);
    bytes[48] = 0xAAU;
    uasset_bulk_compressed_chunk_info chunk;
    uasset_bulk_compressed_stream_info info;
    memset(&chunk, 0, sizeof(chunk));
    memset(&info, 0, sizeof(info));
    CHECK(uasset_bulk_compressed_stream_decode(0U, bytes, 49U, -1, 0U, 1U, &info, &chunk, 1U,
                                               NULL) == UASSET_OK);
    CHECK(info.chunk_size == 131072 && info.chunk_count == 1U &&
          info.compression_format == UASSET_BULK_COMPRESSION_FORMAT_ZLIB);

    CHECK(uasset_bulk_compressed_stream_decode(0U, bytes, 15U, -1, 0U, 1U, &info, &chunk, 1U,
                                               NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    bytes[0] = 0U;
    CHECK(uasset_bulk_compressed_stream_decode(0U, bytes, sizeof(bytes), -1, 0U, 1U, &info, &chunk,
                                               1U, NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    put64(bytes, 0xC1832A9EULL, 0); /* Byte-swapped v1 header tag. */
    CHECK(uasset_bulk_compressed_stream_decode(0U, bytes, sizeof(bytes), -1, 0U, 1U, &info, &chunk,
                                               1U, NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    put64(bytes + 8, 0ULL, 0);
    CHECK(uasset_bulk_compressed_stream_decode(0U, bytes, sizeof(bytes), -1, 0U, 1U, &info, &chunk,
                                               1U, NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_compressor_mapping_and_uncooked_flags(void) {
    CHECK(uasset_bulk_compression_format_from_flags(0U) == UASSET_BULK_COMPRESSION_FORMAT_NONE);
    CHECK(uasset_bulk_compression_format_from_flags(0x01U) == UASSET_BULK_COMPRESSION_FORMAT_ZLIB);
    CHECK(uasset_bulk_compression_format_from_flags(0x02U) == UASSET_BULK_COMPRESSION_FORMAT_GZIP);
    CHECK(uasset_bulk_compression_format_from_flags(0x04U) == UASSET_BULK_COMPRESSION_FORMAT_OODLE);
    CHECK(uasset_bulk_v2_compressor_format(1U, NULL) == UASSET_BULK_COMPRESSION_FORMAT_NONE);
    CHECK(uasset_bulk_v2_compressor_format(2U, NULL) == UASSET_BULK_COMPRESSION_FORMAT_OODLE);
    CHECK(uasset_bulk_v2_compressor_format(3U, NULL) == UASSET_BULK_COMPRESSION_FORMAT_ZLIB);
    CHECK(uasset_bulk_v2_compressor_format(4U, NULL) == UASSET_BULK_COMPRESSION_FORMAT_GZIP);
    CHECK(uasset_bulk_v2_compressor_format(5U, NULL) == UASSET_BULK_COMPRESSION_FORMAT_LZ4);
    CHECK(uasset_bulk_v2_compressor_format(0U, "ZLIB") == UASSET_BULK_COMPRESSION_FORMAT_ZLIB);
    CHECK(uasset_bulk_v2_compressor_format(9U, NULL) == UASSET_BULK_COMPRESSION_FORMAT_NONE);

    /* Uncooked flag normalization preserves SerializeCompressedZLIB across record encoding. */
    const uint32_t stored = UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB |
                            UASSET_BULK_FLAG_FORCE_SINGLE_ELEMENT_SERIALIZATION |
                            UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    uint32_t flags = 0U;
    CHECK(uasset_bulk_record_normalize_uncooked_flags(stored, UASSET_BULK_PLACEMENT_INLINE, &flags,
                                                      NULL) == UASSET_OK);
    uasset_bulk_record_info record;
    memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = flags;
    record.size_on_disk = 1;
    uint8_t out[64] = {0};
    size_t consumed = 0U;
    CHECK(uasset_bulk_record_encode(&record, 0U, out, sizeof(out), &consumed, NULL) == UASSET_OK);
    uasset_bulk_record_info decoded;
    memset(&decoded, 0, sizeof(decoded));
    CHECK(uasset_bulk_record_decode(0U, out, consumed, &decoded, &consumed, NULL) == UASSET_OK);
    CHECK(decoded.is_compressed == 1U &&
          (decoded.flags & UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB) != 0U);
}

int main(void) {
    test_v1_v2_roundtrip();
    test_malformed_and_bounds();
    test_compressor_mapping_and_uncooked_flags();
    if (g_failures == 0) {
        printf("[PASS] integration.c.assets.legacy_compressed_stream\n");
        return 0;
    }
    return 1;
}
