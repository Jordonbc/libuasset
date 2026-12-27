// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/compressed_buffer.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void be32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0; i < 4U; ++i) {
        out[i] = (uint8_t)(value >> (24U - 8U * i));
    }
}

static void be64(uint8_t* out, uint64_t value) {
    for (uint32_t i = 0; i < 8U; ++i) {
        out[i] = (uint8_t)(value >> (56U - 8U * i));
    }
}

static uint32_t test_crc(const uint8_t* data, size_t size) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < size; ++i) {
        crc ^= (uint32_t)data[i] << 24U;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80000000U) ? ((crc << 1U) ^ 0x04C11DB7U) : (crc << 1U);
        }
    }
    return crc;
}

static void patch_crc(uint8_t* out, size_t covered_size) {
    be32(out + 4, test_crc(out + 8, covered_size));
}

static size_t build_header(uint8_t* out, uint8_t method, uint32_t block_count, uint64_t raw_size,
                           uint64_t compressed_size, const uint8_t* hash) {
    memset(out, 0, 64U);
    be32(out, 0xB7756362U);
    out[8] = method;
    out[9] = 2U;
    out[10] = 7U;
    out[11] = 16U;
    be32(out + 12, block_count);
    be64(out + 16, raw_size);
    be64(out + 24, compressed_size);
    memcpy(out + 32, hash, 32U);
    patch_crc(out, 56U);
    return 64U;
}

static void test_crc_primitive(void) {
    const uint8_t text[] = "123456789";
    uint32_t crc = 0;
    CHECK(uasset_crc32_mpeg(text, sizeof(text) - 1U, 0xFFFFFFFFU, &crc, NULL) == UASSET_OK);
    CHECK(crc == 0x0376E6E7U);
    CHECK(uasset_crc32_mpeg(text, sizeof(text) - 1U, 0xFFFFFFFFU, &crc, NULL) == UASSET_OK);
    uint32_t unchanged = 0x12345678U;
    CHECK(uasset_crc32_mpeg(NULL, 1U, 0xFFFFFFFFU, &unchanged, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == 0x12345678U);
    CHECK(uasset_crc32_mpeg(text, 0U, 0xFFFFFFFFU, &unchanged, NULL) == UASSET_OK);
    CHECK(unchanged == 0xFFFFFFFFU);
}

static void test_none_method(void) {
    uint8_t hash[32] = {0};
    hash[0] = 0xAAU;
    hash[31] = 0x55U;
    uint8_t buffer[96] = {0};
    size_t size = build_header(buffer, 0U, 0U, 3U, 67U, hash);
    buffer[size++] = 'a';
    buffer[size++] = 'b';
    buffer[size++] = 'c';
    buffer[size++] = 0xEEU; /* trailing bytes are allowed */
    uasset_compressed_buffer_info info;
    memset(&info, 0x5A, sizeof(info));
    size_t consumed = 123U;
    CHECK(uasset_compressed_buffer_decode(buffer, size, &info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 67U && info.struct_size == sizeof(info));
    CHECK(info.magic == 0xB7756362U && info.crc32 == test_crc(buffer + 8, 56U));
    CHECK(info.method == UASSET_COMPRESSED_METHOD_NONE && info.method_known == 1U &&
          info.crc_matches == 1U);
    CHECK(info.compressor == 2U && info.compression_level == 7U &&
          info.block_size_exponent == 16U && info.block_count == 0U);
    CHECK(info.total_raw_size == 3U && info.total_compressed_size == 67U);
    CHECK(info.raw_hash[0] == 0xAAU && info.raw_hash[31] == 0x55U);

    uasset_compressed_buffer_info unchanged = info;
    consumed = 999U;
    CHECK(uasset_compressed_buffer_decode(buffer, 4U, &unchanged, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          consumed == 999U);
    CHECK(memcmp(&unchanged, &info, sizeof(info)) == 0);
    CHECK(uasset_compressed_buffer_decode(NULL, size, &unchanged, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_compressed_block_table(void) {
    uint8_t hash[32] = {0};
    uint8_t buffer[96] = {0};
    size_t size = build_header(buffer, 4U, 2U, 5U, 75U, hash);
    be32(buffer + size, 2U);
    be32(buffer + size + 4U, 1U);
    size += 8U;
    patch_crc(buffer, 56U + 8U);
    buffer[size++] = 1U;
    buffer[size++] = 2U;
    buffer[size++] = 3U;
    uasset_compressed_buffer_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_compressed_buffer_decode(buffer, size, &info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 75U && info.method == UASSET_COMPRESSED_METHOD_LZ4 &&
          info.block_count == 2U && info.total_raw_size == 5U);

    /* Block sum mismatch. */
    uint8_t bad[96] = {0};
    size_t bad_size = build_header(bad, 3U, 1U, 5U, 72U, hash);
    be32(bad + bad_size, 3U);
    bad_size += 4U;
    patch_crc(bad, 56U + 4U);
    bad[bad_size++] = 1U;
    bad[bad_size++] = 2U;
    bad[bad_size++] = 3U;
    bad[bad_size++] = 0U;
    info = (uasset_compressed_buffer_info){0};
    consumed = 77U;
    CHECK(uasset_compressed_buffer_decode(bad, bad_size, &info, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          consumed == 77U && info.struct_size == 0U);

    /* Unknown method is an unsupported compression boundary. */
    uint8_t unknown[96] = {0};
    const size_t unknown_size = build_header(unknown, 9U, 0U, 0U, 64U, hash);
    info = (uasset_compressed_buffer_info){0};
    CHECK(uasset_compressed_buffer_decode(unknown, unknown_size, &info, &consumed, NULL) ==
              UASSET_ERROR_UNSUPPORTED_COMPRESSION &&
          info.struct_size == 0U && consumed == 77U);

    /* CRC mismatch. */
    uint8_t crc_bad[96] = {0};
    const size_t crc_size = build_header(crc_bad, 0U, 0U, 0U, 64U, hash);
    crc_bad[20] ^= 1U;
    info = (uasset_compressed_buffer_info){0};
    consumed = 77U;
    CHECK(uasset_compressed_buffer_decode(crc_bad, crc_size, &info, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          info.struct_size == 0U && consumed == 77U);

    /* Magic mismatch and inconsistent None sizes. */
    uint8_t magic_bad[96] = {0};
    const size_t magic_size = build_header(magic_bad, 0U, 0U, 0U, 64U, hash);
    magic_bad[0] ^= 0xFFU;
    CHECK(uasset_compressed_buffer_decode(magic_bad, magic_size, &info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    uint8_t size_bad[96] = {0};
    const size_t size_bad_len = build_header(size_bad, 0U, 0U, 2U, 64U, hash);
    CHECK(uasset_compressed_buffer_decode(size_bad, size_bad_len, &info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_crc_primitive();
    test_none_method();
    test_compressed_block_table();
    return GFailures == 0 ? 0 : 1;
}
