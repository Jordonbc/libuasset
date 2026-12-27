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
    for (uint32_t i = 0U; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (24U - 8U * i));
}
static void be64(uint8_t* out, uint64_t value) {
    for (uint32_t i = 0U; i < 8U; ++i)
        out[i] = (uint8_t)(value >> (56U - 8U * i));
}
static uint32_t test_crc(const uint8_t* data, size_t size) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < size; ++i) {
        crc ^= (uint32_t)data[i] << 24U;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 0x80000000U) ? ((crc << 1U) ^ 0x04C11DB7U) : (crc << 1U);
    }
    return crc;
}
static void patch_crc(uint8_t* out, size_t covered_size) {
    be32(out + 4U, test_crc(out + 8U, covered_size));
}
static void put_header(uint8_t* out, uint8_t method, uint32_t block_count, uint64_t raw_size,
                       uint64_t compressed_size, const uint8_t* hash) {
    memset(out, 0, 64U);
    be32(out, 0xB7756362U);
    out[8] = method;
    be32(out + 12U, block_count);
    be64(out + 16U, raw_size);
    be64(out + 24U, compressed_size);
    memcpy(out + 32U, hash, 32U);
    patch_crc(out, 56U);
}

/* Official BLAKE3 test vector for the 3-byte input "abc". */
static const uint8_t GBLAKE3_ABC[32] = {
    0x64, 0x37, 0xB3, 0xAC, 0x38, 0x46, 0x51, 0x33, 0xFF, 0xB6, 0x3B, 0x75, 0x27, 0x3A, 0x8D, 0xB5,
    0x48, 0xC5, 0x58, 0x46, 0x5D, 0x79, 0xDB, 0x03, 0xFD, 0x35, 0x9C, 0x6C, 0xD5, 0xBD, 0x9D, 0x85};

static void test_raw_hash_and_blocks(void) {
    uint8_t buffer[96] = {0};
    put_header(buffer, UASSET_COMPRESSED_METHOD_NONE, 0U, 3U, 67U, GBLAKE3_ABC);
    buffer[64] = 'a';
    buffer[65] = 'b';
    buffer[66] = 'c';
    size_t consumed = 0U;
    uint8_t matches = 0U;
    CHECK(uasset_compressed_buffer_verify_raw_hash(buffer, 67U, &consumed, &matches, NULL) ==
          UASSET_OK);
    CHECK(consumed == 67U && matches == 1U);
    buffer[65] = 'X';
    CHECK(uasset_compressed_buffer_verify_raw_hash(buffer, 67U, NULL, &matches, NULL) ==
              UASSET_OK &&
          matches == 0U);
    uint8_t unchanged = 9U;
    CHECK(uasset_compressed_buffer_verify_raw_hash(buffer, 67U, &consumed, &unchanged, NULL) ==
          UASSET_OK);
    CHECK(uasset_compressed_buffer_verify_raw_hash(NULL, 67U, &consumed, &matches, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_compressed_buffer_verify_raw_hash(buffer, 67U, NULL, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uint64_t offset = 99U;
    uint64_t size = 99U;
    CHECK(uasset_compressed_buffer_get_block(buffer, 67U, 0U, &offset, &size, NULL) == UASSET_OK);
    CHECK(offset == 64U && size == 3U);
    CHECK(uasset_compressed_buffer_get_block(buffer, 67U, 1U, &offset, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uint8_t hash[32] = {0};
    uint8_t lz4[96] = {0};
    put_header(lz4, UASSET_COMPRESSED_METHOD_LZ4, 2U, 5U, 75U, hash);
    be32(lz4 + 64U, 2U);
    be32(lz4 + 68U, 1U);
    patch_crc(lz4, 56U + 8U);
    lz4[72] = 1U;
    lz4[73] = 2U;
    lz4[74] = 3U;
    CHECK(uasset_compressed_buffer_get_block(lz4, 75U, 0U, &offset, &size, NULL) == UASSET_OK);
    CHECK(offset == 72U && size == 2U);
    CHECK(uasset_compressed_buffer_get_block(lz4, 75U, 1U, &offset, &size, NULL) == UASSET_OK);
    CHECK(offset == 74U && size == 1U);
    CHECK(uasset_compressed_buffer_get_block(lz4, 75U, 2U, &offset, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_compressed_buffer_verify_raw_hash(lz4, 75U, NULL, &matches, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_raw_hash_and_blocks();
    return GFailures == 0 ? 0 : 1;
}
