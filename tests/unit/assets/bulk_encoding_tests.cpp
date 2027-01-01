// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/compressed_buffer.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(value >> (8U * byte)));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        const std::uint32_t byte = swapped ? 7U - index : index;
        out.push_back(static_cast<std::uint8_t>(value >> (8U * byte)));
    }
}

void put_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>(value >> 8U));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value >> 8U));
    }
}

void put_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (24U - 8U * index)));
    }
}

void put_be64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (56U - 8U * index)));
    }
}

std::uint32_t test_crc(const std::uint8_t* data, std::size_t size) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (std::size_t i = 0U; i < size; ++i) {
        crc ^= static_cast<std::uint32_t>(data[i]) << 24U;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80000000U) != 0U ? (crc << 1U) ^ 0x04C11DB7U : (crc << 1U);
        }
    }
    return crc;
}

constexpr std::uint8_t GBLAKE3_ABC_20[20] = {0x64U, 0x37U, 0xB3U, 0xACU, 0x38U, 0x46U, 0x51U,
                                             0x33U, 0xFFU, 0xB6U, 0x3BU, 0x75U, 0x27U, 0x3AU,
                                             0x8DU, 0xB5U, 0x48U, 0xC5U, 0x58U, 0x46U};

constexpr std::uint8_t GBLAKE3_ABC_32[32] = {
    0x64U, 0x37U, 0xB3U, 0xACU, 0x38U, 0x46U, 0x51U, 0x33U, 0xFFU, 0xB6U, 0x3BU,
    0x75U, 0x27U, 0x3AU, 0x8DU, 0xB5U, 0x48U, 0xC5U, 0x58U, 0x46U, 0x5DU, 0x79U,
    0xDBU, 0x03U, 0xFDU, 0x35U, 0x9CU, 0x6CU, 0xD5U, 0xBDU, 0x9DU, 0x85U};

uasset_bulk_record_info base_record() {
    uasset_bulk_record_info record{};
    record.struct_size = sizeof(record);
    return record;
}

void test_uncooked_flag_normalization() {
    const std::uint32_t stored =
        UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE | UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB |
        UASSET_BULK_FLAG_FORCE_SINGLE_ELEMENT_SERIALIZATION |
        UASSET_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE | UASSET_BULK_FLAG_NO_OFFSET_FIX_UP |
        UASSET_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD | UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD |
        UASSET_BULK_FLAG_FORCE_NOT_INLINE_PAYLOAD | UASSET_BULK_FLAG_SINGLE_USE | 0x00100000U;
    std::uint32_t flags = 0U;
    CHECK(uasset_bulk_record_normalize_uncooked_flags(stored, UASSET_BULK_PLACEMENT_INLINE, &flags,
                                                      nullptr) == UASSET_OK);
    CHECK(flags == (UASSET_BULK_FLAG_SINGLE_USE | UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB |
                    UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD | 0x00100000U));
    CHECK(uasset_bulk_record_normalize_uncooked_flags(stored, UASSET_BULK_PLACEMENT_END_OF_PACKAGE,
                                                      &flags, nullptr) == UASSET_OK);
    CHECK(flags == (UASSET_BULK_FLAG_SINGLE_USE | UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB |
                    UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE | 0x00100000U));
    std::uint32_t untouched = 0x1234U;
    CHECK(uasset_bulk_record_normalize_uncooked_flags(stored, UASSET_BULK_PLACEMENT_INLINE, nullptr,
                                                      nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_bulk_record_normalize_uncooked_flags(0x80000000U, UASSET_BULK_PLACEMENT_INLINE,
                                                      &untouched,
                                                      nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(untouched == 0x1234U);
    CHECK(uasset_bulk_record_normalize_uncooked_flags(0U, UASSET_BULK_PLACEMENT_SEPARATE_FILE,
                                                      &untouched, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(untouched == 0x1234U);
}

void test_bulk_record_vectors(bool swapped) {
    uasset_bulk_record_info record = base_record();
    record.element_count = 4;
    record.size_on_disk = 16;
    record.offset = 40;
    std::array<std::uint8_t, 64> buffer{};
    std::size_t consumed = 0U;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> expected;
    put_word(expected, 0U, swapped);
    put_word(expected, 4U, swapped);
    put_word(expected, 16U, swapped);
    put_u64(expected, 40U, swapped);
    CHECK(consumed == expected.size() &&
          std::memcmp(buffer.data(), expected.data(), expected.size()) == 0);

    /* Automatic Size64Bit when count/size exceed int32. */
    record.element_count = 7;
    record.size_on_disk = 3000000000LL;
    record.offset = 44;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, nullptr) == UASSET_OK);
    expected.clear();
    put_word(expected, UASSET_BULK_FLAG_SIZE_64BIT, swapped);
    put_u64(expected, 7U, swapped);
    put_u64(expected, 3000000000ULL, swapped);
    put_u64(expected, 44U, swapped);
    CHECK(consumed == expected.size() &&
          std::memcmp(buffer.data(), expected.data(), expected.size()) == 0);

    /* Extended record with BadDataVersion and duplicate fields. */
    record = base_record();
    record.flags = UASSET_BULK_FLAG_SIZE_64BIT | UASSET_BULK_FLAG_BAD_DATA_VERSION |
                   UASSET_BULK_FLAG_DUPLICATE_NON_OPTIONAL_PAYLOAD;
    record.element_count = 9;
    record.size_on_disk = 18;
    record.offset = 77;
    record.has_bad_data_version = 1U;
    record.bad_data_version = 0x1234U;
    record.has_duplicate = 1U;
    record.duplicate_flags = 0x55U;
    record.duplicate_size_on_disk = 5;
    record.duplicate_offset = 99;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, nullptr) == UASSET_OK);
    expected.clear();
    put_word(expected, record.flags, swapped);
    put_u64(expected, 9U, swapped);
    put_u64(expected, 18U, swapped);
    put_u64(expected, 77U, swapped);
    put_u16(expected, 0x1234U, swapped);
    put_word(expected, 0x55U, swapped);
    put_u64(expected, 5U, swapped);
    put_u64(expected, 99U, swapped);
    CHECK(consumed == expected.size() &&
          std::memcmp(buffer.data(), expected.data(), expected.size()) == 0);

    /* Unknown bits survive; malformed/unsupported forms are rejected atomically. */
    record = base_record();
    record.flags = 0x00100000U;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, nullptr) == UASSET_OK);
    uasset_bulk_record_info decoded{};
    std::size_t decode_consumed = 0U;
    CHECK(uasset_bulk_record_decode(swapped ? 1U : 0U, buffer.data(), consumed, &decoded,
                                    &decode_consumed, nullptr) == UASSET_OK);
    CHECK(decoded.flags == 0x00100000U && decoded.has_unknown_flags != 0U);
    buffer.fill(0xA5U);
    std::size_t unchanged = 33U;
    record.flags = UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &unchanged, nullptr) == UASSET_OK);
    CHECK(unchanged == 20U);
    CHECK(uasset_bulk_record_decode(swapped ? 1U : 0U, buffer.data(), unchanged, &decoded,
                                    &decode_consumed, nullptr) == UASSET_OK);
    CHECK(decoded.is_compressed != 0U);
    unchanged = 33U;
    record.flags = UASSET_BULK_FLAG_BAD_DATA_VERSION;
    record.has_bad_data_version = 0U;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &unchanged, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == 33U);
    record = base_record();
    record.size_on_disk = 1;
    CHECK(uasset_bulk_record_encode(&record, 0U, buffer.data(), 10U, &unchanged, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == 33U);
}

void test_uncooked_emission(bool swapped) {
    uasset_bulk_record_info record = base_record();
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE | UASSET_BULK_FLAG_NO_OFFSET_FIX_UP |
                   UASSET_BULK_FLAG_FORCE_SINGLE_ELEMENT_SERIALIZATION;
    record.element_count = 2;
    record.size_on_disk = 3;
    record.offset = 10;
    const std::uint8_t payload[3] = {'a', 'b', 'c'};
    std::array<std::uint8_t, 32> out{};
    std::size_t consumed = 0U;
    CHECK(uasset_bulk_record_encode_uncooked(&record, swapped ? 1U : 0U,
                                             UASSET_BULK_PLACEMENT_INLINE, payload, 3U, out.data(),
                                             out.size(), &consumed, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> expected;
    put_word(expected, UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD, swapped);
    put_word(expected, 2U, swapped);
    put_word(expected, 3U, swapped);
    put_u64(expected, 10U, swapped);
    expected.insert(expected.end(), payload, payload + 3U);
    CHECK(consumed == expected.size() &&
          std::memcmp(out.data(), expected.data(), expected.size()) == 0);

    /* Zero-size inline emits the record only (no stray bytes). */
    record.size_on_disk = 0;
    record.element_count = 0;
    record.offset = 5;
    out.fill(0xA5U);
    CHECK(uasset_bulk_record_encode_uncooked(&record, swapped ? 1U : 0U,
                                             UASSET_BULK_PLACEMENT_INLINE, nullptr, 0U, out.data(),
                                             out.size(), &consumed, nullptr) == UASSET_OK);
    expected.clear();
    put_word(expected, UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD, swapped);
    put_word(expected, 0U, swapped);
    put_word(expected, 0U, swapped);
    put_u64(expected, 5U, swapped);
    CHECK(consumed == expected.size() &&
          std::memcmp(out.data(), expected.data(), expected.size()) == 0 && out[consumed] == 0xA5U);

    /* End-of-package emits only the normalized record. */
    record.size_on_disk = 3;
    record.element_count = 2;
    CHECK(uasset_bulk_record_encode_uncooked(
              &record, swapped ? 1U : 0U, UASSET_BULK_PLACEMENT_END_OF_PACKAGE, nullptr, 0U,
              out.data(), out.size(), &consumed, nullptr) == UASSET_OK);
    expected.clear();
    put_word(expected, UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE, swapped);
    put_word(expected, 2U, swapped);
    put_word(expected, 3U, swapped);
    put_u64(expected, 5U, swapped);
    CHECK(consumed == expected.size() &&
          std::memcmp(out.data(), expected.data(), expected.size()) == 0);

    std::size_t unchanged = 44U;
    out.fill(0xCCU);
    CHECK(uasset_bulk_record_encode_uncooked(
              &record, swapped ? 1U : 0U, UASSET_BULK_PLACEMENT_INLINE, payload, 2U, out.data(),
              out.size(), &unchanged, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == 44U && out[0] == 0xCCU);
}

void test_editor_prefix_vectors(bool swapped) {
    uasset_editor_bulk_data_info info{};
    info.struct_size = sizeof(info);
    info.flags = UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                 UASSET_EDITOR_BULK_FLAG_HAS_REGISTERED | UASSET_EDITOR_BULK_FLAG_IS_TORN_OFF |
                 UASSET_EDITOR_BULK_FLAG_WAS_DETACHED |
                 UASSET_EDITOR_BULK_FLAG_LEGACY_KEY_WAS_GUID_DERIVED;
    info.bulk_data_id_words[0] = 0x11223344U;
    info.bulk_data_id_words[1] = 0x55667788U;
    info.bulk_data_id_words[2] = 0x99AABBCCU;
    info.bulk_data_id_words[3] = 0xDDEEFF00U;
    for (std::size_t i = 0U; i < 20U; ++i)
        info.payload_content_id[i] = static_cast<std::uint8_t>(0x80U + i);
    info.payload_size = 0;
    info.has_offset_in_file = 1U;
    info.offset_in_file = 64;
    std::array<std::uint8_t, 64> buffer{};
    std::size_t consumed = 0U;
    CHECK(uasset_editor_bulk_data_encode(&info, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                         &consumed, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> expected;
    put_word(expected, UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE, swapped);
    for (std::size_t i = 0U; i < 4U; ++i)
        put_word(expected, info.bulk_data_id_words[i], swapped);
    expected.insert(expected.end(), info.payload_content_id, info.payload_content_id + 20U);
    put_u64(expected, 0U, swapped);
    put_u64(expected, 64U, swapped);
    CHECK(consumed == expected.size() &&
          std::memcmp(buffer.data(), expected.data(), expected.size()) == 0);
    uasset_editor_bulk_data_info decoded{};
    std::size_t read = 0U;
    CHECK(uasset_editor_bulk_data_decode(swapped ? 1U : 0U, buffer.data(), consumed, &decoded,
                                         &read, nullptr) == UASSET_OK);
    CHECK(read == expected.size() && decoded.bulk_data_id_words[0] == 0x11223344U &&
          decoded.offset_in_file == 64 && decoded.legacy_key_was_guid_derived == 0U &&
          decoded.has_registered == 0U);

    /* Trailer form is exactly 48 bytes and rejects OffsetInFile presence. */
    info.flags = UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER;
    info.has_offset_in_file = 0U;
    CHECK(uasset_editor_bulk_data_encode(&info, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                         &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == 48U);
    info.has_offset_in_file = 1U;
    std::size_t unchanged = 77U;
    buffer.fill(0xEEU);
    CHECK(uasset_editor_bulk_data_encode(&info, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                         &unchanged, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == 77U && buffer[0] == 0xEEU);
    info.flags =
        UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER | UASSET_EDITOR_BULK_FLAG_IS_VIRTUALIZED;
    info.has_offset_in_file = 0U;
    CHECK(uasset_editor_bulk_data_encode(&info, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                         &unchanged, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(unchanged == 77U);
}

void test_content_id_and_compressed_none() {
    const std::uint8_t abc[3] = {'a', 'b', 'c'};
    std::uint8_t hash[20] = {};
    CHECK(uasset_editor_bulk_payload_content_id(abc, sizeof(abc), hash, nullptr) == UASSET_OK);
    CHECK(std::memcmp(hash, GBLAKE3_ABC_20, sizeof(hash)) == 0);
    std::uint8_t untouched[20] = {};
    std::memset(untouched, 0xAA, sizeof(untouched));
    CHECK(uasset_editor_bulk_payload_content_id(nullptr, 1U, untouched, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched[0] == 0xAAU);

    std::vector<std::uint8_t> expected;
    put_be32(expected, 0xB7756362U);
    put_be32(expected, 0U);
    expected.push_back(0U);
    expected.push_back(2U);
    expected.push_back(7U);
    expected.push_back(16U);
    put_be32(expected, 0U);
    put_be64(expected, 3U);
    put_be64(expected, 67U);
    expected.insert(expected.end(), GBLAKE3_ABC_32, GBLAKE3_ABC_32 + 32U);
    const std::uint32_t crc = test_crc(expected.data() + 8U, 56U);
    expected[4] = static_cast<std::uint8_t>(crc >> 24U);
    expected[5] = static_cast<std::uint8_t>((crc >> 16U) & 0xFFU);
    expected[6] = static_cast<std::uint8_t>((crc >> 8U) & 0xFFU);
    expected[7] = static_cast<std::uint8_t>(crc & 0xFFU);
    expected.insert(expected.end(), abc, abc + 3U);

    std::array<std::uint8_t, 96> out{};
    std::size_t consumed = 0U;
    CHECK(uasset_compressed_buffer_encode_none(abc, 3U, 2U, 7U, 16U, out.data(), out.size(),
                                               &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == expected.size() &&
          std::memcmp(out.data(), expected.data(), expected.size()) == 0);
    uasset_compressed_buffer_info info{};
    std::size_t decoded = 0U;
    CHECK(uasset_compressed_buffer_decode(out.data(), consumed, &info, &decoded, nullptr) ==
          UASSET_OK);
    CHECK(decoded == consumed && info.method == UASSET_COMPRESSED_METHOD_NONE &&
          info.total_raw_size == 3U && info.total_compressed_size == 67U && info.block_count == 0U);
    std::uint8_t matches = 0U;
    CHECK(uasset_compressed_buffer_verify_raw_hash(out.data(), consumed, &decoded, &matches,
                                                   nullptr) == UASSET_OK);
    CHECK(matches == 1U && decoded == consumed);

    /* Zero-size None buffer is exactly the 64-byte header. */
    CHECK(uasset_compressed_buffer_encode_none(nullptr, 0U, 0U, 0U, 0U, out.data(), out.size(),
                                               &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == 64U);
    std::size_t unchanged = 55U;
    out.fill(0xA5U);
    CHECK(uasset_compressed_buffer_encode_none(abc, 3U, 0U, 0U, 0U, out.data(), 66U, &unchanged,
                                               nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == 55U && out[0] == 0xA5U);
}

} // namespace

int main() {
    test_uncooked_flag_normalization();
    for (int swapped = 0; swapped <= 1; ++swapped) {
        test_bulk_record_vectors(swapped != 0);
        test_uncooked_emission(swapped != 0);
        test_editor_prefix_vectors(swapped != 0);
    }
    test_content_id_and_compressed_none();
    return GFailures != 0 ? 1 : 0;
}
