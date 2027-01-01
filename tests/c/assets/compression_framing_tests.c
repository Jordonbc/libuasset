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

static void put_le32(uint8_t* out, uint32_t value) {
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
        out[shift / 8U] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static void put_le64(uint8_t* out, uint64_t value) {
    for (unsigned shift = 0; shift < 64U; shift += 8U) {
        out[shift / 8U] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static void test_uncooked_preserves_compressed_flag(void) {
    const uint32_t stored = UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB |
                            UASSET_BULK_FLAG_FORCE_SINGLE_ELEMENT_SERIALIZATION |
                            UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    uint32_t flags = 0U;
    CHECK(uasset_bulk_record_normalize_uncooked_flags(stored, UASSET_BULK_PLACEMENT_INLINE, &flags,
                                                      NULL) == UASSET_OK);
    CHECK((flags & UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB) != 0U);
    CHECK((flags & UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD) != 0U);
    CHECK((flags & UASSET_BULK_FLAG_FORCE_SINGLE_ELEMENT_SERIALIZATION) == 0U);
}

static void test_encode_uncooked_compressed_contract(void) {
    const uint8_t chunk_bytes[2] = {1U, 2U};
    const uasset_bulk_compressed_chunk_input chunk = {sizeof(uasset_bulk_compressed_chunk_input),
                                                      chunk_bytes,
                                                      sizeof(chunk_bytes),
                                                      4,
                                                      {0, 0, 0, 0}};
    uasset_bulk_compressed_encode_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.format = UASSET_BULK_COMPRESSED_FORMAT_V2;
    desc.chunk_size = 8;
    desc.chunk_count = 1U;
    desc.chunks = &chunk;
    uint8_t stream[64] = {0};
    size_t stream_size = 0U;
    CHECK(uasset_bulk_compressed_stream_encode(&desc, stream, sizeof(stream), &stream_size, NULL) ==
          UASSET_OK);

    uasset_bulk_record_info record;
    memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    record.element_count = 1U;
    record.size_on_disk = (int64_t)stream_size;
    record.offset = 0;

    uint8_t out[128] = {0};
    size_t consumed = 0U;
    CHECK(uasset_bulk_record_encode_uncooked(&record, 0U, UASSET_BULK_PLACEMENT_INLINE, stream,
                                             stream_size, out, sizeof(out), &consumed,
                                             NULL) == UASSET_OK);
    CHECK(consumed == 20U + stream_size && memcmp(out + 20, stream, stream_size) == 0);

    const uint8_t raw[3] = {1U, 2U, 3U};
    record.size_on_disk = 3;
    consumed = 77U;
    CHECK(uasset_bulk_record_encode_uncooked(&record, 0U, UASSET_BULK_PLACEMENT_INLINE, raw,
                                             sizeof(raw), out, sizeof(out), &consumed,
                                             NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(consumed == 77U);
}

static void test_bulk_meta_order_known_answer(void) {
    /* Flags=0, ElementCount=4, SizeOnDisk=16, Offset=40 => 20 bytes. */
    uint8_t bytes[20] = {0};
    put_le32(bytes, 0U);
    put_le32(bytes + 4, 4U);
    put_le32(bytes + 8, 16U);
    put_le64(bytes + 12, 40U);
    uasset_bulk_record_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_bulk_record_decode(0U, bytes, sizeof(bytes), &info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 20U && info.flags == 0U && info.element_count == 4 &&
          info.size_on_disk == 16 && info.offset == 40);
    uint8_t encoded[32] = {0};
    memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    info.element_count = 4;
    info.size_on_disk = 16;
    info.offset = 40;
    consumed = 0U;
    CHECK(uasset_bulk_record_encode(&info, 0U, encoded, sizeof(encoded), &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == sizeof(bytes) && memcmp(encoded, bytes, sizeof(bytes)) == 0);
}

static void test_legacy_framing_still_rejects_bad_tag(void) {
    uint8_t bad[16] = {0};
    put_le64(bad, 0x12345678ULL);
    put_le64(bad + 8, 65536ULL);
    uasset_bulk_compressed_framing_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_bulk_compressed_framing_decode(0U, bad, sizeof(bad), &info, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

int main(void) {
    test_uncooked_preserves_compressed_flag();
    test_encode_uncooked_compressed_contract();
    test_bulk_meta_order_known_answer();
    test_legacy_framing_still_rejects_bad_tag();
    if (g_failures == 0) {
        printf("[PASS] integration.c.assets.compression_framing\n");
        return 0;
    }
    return 1;
}
