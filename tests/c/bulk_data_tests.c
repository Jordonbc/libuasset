#include <libuasset/libuasset_bulk_data.h>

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

static void le32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (8U * i));
}
static void le64(uint8_t* out, uint64_t value) {
    for (uint32_t i = 0; i < 8U; ++i)
        out[i] = (uint8_t)(value >> (8U * i));
}
static void be32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (24U - 8U * i));
}
static void be64(uint8_t* out, uint64_t value) {
    for (uint32_t i = 0; i < 8U; ++i)
        out[i] = (uint8_t)(value >> (56U - 8U * i));
}

static void test_bulk_record_vectors(void) {
    const uint8_t tv13[20] = {0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x10, 0x00,
                              0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    lu_bulk_record_info info;
    memset(&info, 0x5A, sizeof(info));
    size_t consumed = 99U;
    CHECK(lu_bulk_record_decode(0U, tv13, sizeof(tv13), &info, &consumed, NULL) == LU_OK);
    CHECK(consumed == 20U && info.struct_size == sizeof(info) && info.flags == 0U);
    CHECK(info.element_count == 4 && info.size_on_disk == 16 && info.offset == 40);
    CHECK(info.has_bad_data_version == 0U && info.has_duplicate == 0U);
    CHECK(info.placement == LU_BULK_PLACEMENT_NONE && info.is_compressed == 0U &&
          info.has_unknown_flags == 0U);

    uint8_t swapped[20] = {0};
    be32(swapped, 0U);
    be32(swapped + 4, 4U);
    be32(swapped + 8, 16U);
    be64(swapped + 12, 40U);
    lu_bulk_record_info swapped_info;
    memset(&swapped_info, 0, sizeof(swapped_info));
    consumed = 0U;
    CHECK(lu_bulk_record_decode(1U, swapped, sizeof(swapped), &swapped_info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 20U && swapped_info.element_count == 4 && swapped_info.size_on_disk == 16 &&
          swapped_info.offset == 40);

    uint8_t extended[46] = {0};
    const uint32_t flags = LU_BULK_FLAG_SIZE_64BIT | LU_BULK_FLAG_BAD_DATA_VERSION |
                           LU_BULK_FLAG_DUPLICATE_NON_OPTIONAL_PAYLOAD |
                           LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    size_t pos = 0U;
    le32(extended + pos, flags);
    pos += 4U;
    le64(extended + pos, 2U);
    pos += 8U;
    le64(extended + pos, 100U);
    pos += 8U;
    le64(extended + pos, 0x100000000ULL);
    pos += 8U;
    extended[pos] = 0x34U;
    extended[pos + 1U] = 0x12U;
    pos += 2U;
    le32(extended + pos, 0x5678U);
    pos += 4U;
    le32(extended + pos, 7U);
    pos += 4U;
    le64(extended + pos, 9U);
    pos += 8U;
    CHECK(pos == sizeof(extended));
    lu_bulk_record_info extended_info;
    memset(&extended_info, 0, sizeof(extended_info));
    consumed = 0U;
    CHECK(lu_bulk_record_decode(0U, extended, sizeof(extended), &extended_info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == sizeof(extended) && extended_info.element_count == 2 &&
          extended_info.size_on_disk == 100 && extended_info.offset == 0x100000000LL);
    CHECK(extended_info.has_bad_data_version == 1U && extended_info.bad_data_version == 0x1234U);
    CHECK(extended_info.has_duplicate == 1U && extended_info.duplicate_flags == 0x5678U &&
          extended_info.duplicate_size_on_disk == 7 && extended_info.duplicate_offset == 9);
    CHECK(extended_info.placement == LU_BULK_PLACEMENT_END_OF_PACKAGE);

    const uint32_t placement_flags[] = {
        LU_BULK_FLAG_FORCE_INLINE_PAYLOAD, LU_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE,
        LU_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD, LU_BULK_FLAG_LAZY_LOADABLE};
    const uint32_t placement_expected[] = {
        LU_BULK_PLACEMENT_INLINE, LU_BULK_PLACEMENT_SEPARATE_FILE,
        LU_BULK_PLACEMENT_WORKSPACE_DOMAIN, LU_BULK_PLACEMENT_UNKNOWN};
    for (size_t i = 0U; i < 4U; ++i) {
        uint8_t one[20] = {0};
        le32(one, placement_flags[i]);
        lu_bulk_record_info placed;
        memset(&placed, 0, sizeof(placed));
        CHECK(lu_bulk_record_decode(0U, one, sizeof(one), &placed, &consumed, NULL) == LU_OK);
        CHECK(placed.placement == placement_expected[i]);
    }

    uint8_t compressed[20] = {0};
    le32(compressed,
         LU_BULK_FLAG_FORCE_INLINE_PAYLOAD | LU_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB | 0x80000000U);
    lu_bulk_record_info compressed_info;
    memset(&compressed_info, 0, sizeof(compressed_info));
    CHECK(lu_bulk_record_decode(0U, compressed, sizeof(compressed), &compressed_info, &consumed,
                                NULL) == LU_OK);
    CHECK(compressed_info.is_compressed == 1U && compressed_info.has_unknown_flags == 1U);
    CHECK(lu_bulk_record_validate_payload_support(&compressed_info, NULL) ==
          LU_ERROR_UNSUPPORTED_COMPRESSION);
    compressed_info.flags = LU_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    compressed_info.is_compressed = 0U;
    CHECK(lu_bulk_record_validate_payload_support(&compressed_info, NULL) == LU_OK);
    CHECK(lu_bulk_record_validate_payload_support(NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);
}

static void test_bulk_record_rejections(void) {
    uint8_t negative[20] = {0};
    le32(negative + 4, 0xFFFFFFFFU);
    lu_bulk_record_info sentinel;
    memset(&sentinel, 0x77, sizeof(sentinel));
    lu_bulk_record_info unchanged = sentinel;
    size_t consumed = 777U;
    CHECK(lu_bulk_record_decode(0U, negative, sizeof(negative), &sentinel, &consumed, NULL) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          consumed == 777U);
    CHECK(memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);

    uint8_t truncated[19] = {0};
    le32(truncated, 0U);
    sentinel = unchanged;
    CHECK(lu_bulk_record_decode(0U, truncated, sizeof(truncated), &sentinel, &consumed, NULL) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          consumed == 777U);
    CHECK(memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
    CHECK(lu_bulk_record_decode(0U, NULL, 0U, &sentinel, &consumed, NULL) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          sentinel.struct_size == unchanged.struct_size);
    CHECK(lu_bulk_record_decode(0U, truncated, sizeof(truncated), NULL, &consumed, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_bulk_record_decode(0U, truncated, sizeof(truncated), &sentinel, NULL, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
}

static void test_editor_bulk(void) {
    uint8_t record[56] = {0};
    size_t pos = 0U;
    le32(record + pos, 0U);
    pos += 4U;
    le32(record + pos, 1U);
    pos += 4U;
    le32(record + pos, 2U);
    pos += 4U;
    le32(record + pos, 3U);
    pos += 4U;
    le32(record + pos, 4U);
    pos += 4U;
    for (uint8_t i = 0U; i < 20U; ++i)
        record[pos++] = i;
    le64(record + pos, 10U);
    pos += 8U;
    le64(record + pos, 1234U);
    pos += 8U;
    CHECK(pos == sizeof(record));
    lu_editor_bulk_data_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(lu_editor_bulk_data_decode(0U, record, sizeof(record), &info, &consumed, NULL) == LU_OK);
    CHECK(consumed == 56U && info.struct_size == sizeof(info) && info.flags == 0U);
    CHECK(info.bulk_data_id_words[0] == 1U && info.bulk_data_id_words[3] == 4U);
    CHECK(info.payload_content_id[0] == 0U && info.payload_content_id[19] == 19U);
    CHECK(info.payload_size == 10 && info.has_offset_in_file == 1U && info.offset_in_file == 1234);
    CHECK(info.has_unknown_flags == 0U && info.is_transient_flags_present == 0U);

    uint8_t virtualized[48] = {0};
    const uint32_t vflags = LU_EDITOR_BULK_FLAG_IS_VIRTUALIZED |
                            LU_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER |
                            LU_EDITOR_BULK_FLAG_HAS_REGISTERED;
    le32(virtualized, vflags);
    le32(virtualized + 4, 0x11111111U);
    le64(virtualized + 40, 0U);
    memset(&info, 0, sizeof(info));
    consumed = 0U;
    CHECK(lu_editor_bulk_data_decode(0U, virtualized, sizeof(virtualized), &info, &consumed,
                                     NULL) == LU_OK);
    CHECK(consumed == 48U && info.has_offset_in_file == 0U &&
          info.is_transient_flags_present == 1U && info.bulk_data_id_words[0] == 0x11111111U);

    uint8_t swapped[48] = {0};
    be32(swapped, LU_EDITOR_BULK_FLAG_IS_COOKED);
    be32(swapped + 4, 7U);
    be64(swapped + 40, 3U);
    memset(&info, 0, sizeof(info));
    consumed = 0U;
    CHECK(lu_editor_bulk_data_decode(1U, swapped, sizeof(swapped), &info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 48U && info.bulk_data_id_words[0] == 7U && info.payload_size == 3 &&
          info.has_offset_in_file == 0U);

    uint8_t negative[48] = {0};
    le32(negative, 0U);
    le64(negative + 40, (uint64_t)-1);
    memset(&info, 0, sizeof(info));
    consumed = 9U;
    CHECK(lu_editor_bulk_data_decode(0U, negative, sizeof(negative), &info, &consumed, NULL) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          consumed == 9U && info.struct_size == 0U);
    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_data_decode(0U, record, 47U, &info, &consumed, NULL) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          info.struct_size == 0U);
    CHECK(lu_editor_bulk_data_decode(0U, NULL, 0U, &info, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
}

static void test_resolution_errors(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    lu_bulk_record_info record;
    memset(&record, 0, sizeof(record));
    uint64_t offset = 99U;
    record.flags = LU_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION &&
          offset == 99U);
    record.flags = LU_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    record.flags = LU_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    record.flags = LU_BULK_FLAG_SIZE_64BIT;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    record.flags = LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.offset = -1;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          offset == 99U);
    record.offset = 5;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &offset, NULL) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          offset == 99U);
    CHECK(lu_package_resolve_bulk_payload_offset(NULL, &record, &offset, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_resolve_bulk_payload_offset(package, NULL, &offset, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, NULL, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_package_release(package);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_bulk_record_vectors();
    test_bulk_record_rejections();
    test_editor_bulk();
    test_resolution_errors();
    return GFailures == 0 ? 0 : 1;
}
