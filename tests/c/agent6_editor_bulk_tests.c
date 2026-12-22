#include <libuasset/libuasset_bulk_editor.h>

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
    for (uint32_t i = 0U; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (8U * i));
}
static void le64(uint8_t* out, uint64_t value) {
    for (uint32_t i = 0U; i < 8U; ++i)
        out[i] = (uint8_t)(value >> (8U * i));
}

static void build_editor_prefix(uint8_t out[56], uint32_t flags, int64_t offset, int64_t size) {
    memset(out, 0, 56U);
    le32(out, flags);
    le32(out + 4U, 0x11111111U);
    le32(out + 8U, 0x22222222U);
    le32(out + 12U, 0x33333333U);
    le32(out + 16U, 0x44444444U);
    for (uint8_t i = 0U; i < 20U; ++i)
        out[20U + i] = i;
    le64(out + 40U, (uint64_t)size);
    le64(out + 48U, (uint64_t)offset);
}

static void test_editor_bulk_branches(void) {
    uint8_t record[56];
    lu_editor_bulk_placement_info info;
    size_t consumed = 0U;

    build_editor_prefix(record, 0U, 100, 10);
    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == LU_OK);
    CHECK(consumed == 56U && info.branch == 6U && info.payload_at_offset_in_file == 1U &&
          info.offset_in_file == 100 && info.payload_size == 10);
    CHECK(info.requires_trailer_lookup == 0U && info.requires_external_source == 0U);

    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_classify(0U, record, 56U, 100U, &info, &consumed, NULL) == LU_OK);
    CHECK(info.branch == 5U && info.payload_at_offset_in_file == 1U);

    build_editor_prefix(record, LU_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                                    LU_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED,
                        200, 30);
    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == LU_OK);
    CHECK(info.branch == LU_EDITOR_BULK_BRANCH_LEGACY_REFERENCE &&
          info.legacy_file_is_compressed == 1U && info.offset_in_file == 200);

    build_editor_prefix(record, LU_EDITOR_BULK_FLAG_REFERENCES_WORKSPACE_DOMAIN, 300, 5);
    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == LU_OK);
    CHECK(info.branch == LU_EDITOR_BULK_BRANCH_WORKSPACE_REFERENCE &&
          info.requires_external_source == 1U);

    build_editor_prefix(record,
                        LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE |
                            LU_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE,
                        400, 8);
    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == LU_OK);
    CHECK(info.branch == LU_EDITOR_BULK_BRANCH_LEGACY_REFERENCE);

    build_editor_prefix(record, LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE, 400, 8);
    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == LU_OK);
    CHECK(info.branch == LU_EDITOR_BULK_BRANCH_SIDECAR_LEGACY &&
          info.payload_at_offset_in_file == 1U);

    build_editor_prefix(record,
                        LU_EDITOR_BULK_FLAG_IS_VIRTUALIZED |
                            LU_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER,
                        0, 12);
    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_classify(0U, record, 48U, 48U, &info, &consumed, NULL) == LU_OK);
    CHECK(consumed == 48U && info.branch == LU_EDITOR_BULK_BRANCH_TRAILER &&
          info.has_conflicting_trailer_virtualized_flags == 1U &&
          info.requires_trailer_lookup == 1U && info.has_offset_in_file == 0U);

    build_editor_prefix(record, LU_EDITOR_BULK_FLAG_IS_COOKED, 0, 1);
    memset(&info, 0, sizeof(info));
    CHECK(lu_editor_bulk_classify(0U, record, 48U, 48U, &info, &consumed, NULL) == LU_OK);
    CHECK(consumed == 48U && info.branch == LU_EDITOR_BULK_BRANCH_VIRTUALIZED_OR_COOKED &&
          info.requires_external_source == 1U);

    memset(&info, 0x5A, sizeof(info));
    const lu_editor_bulk_placement_info sentinel = info;
    consumed = 77U;
    CHECK(lu_editor_bulk_classify(0U, record, 47U, 48U, &info, &consumed, NULL) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          consumed == 77U && memcmp(&info, &sentinel, sizeof(info)) == 0);
    CHECK(lu_editor_bulk_classify(0U, NULL, 0U, 0U, &info, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(lu_editor_bulk_classify(0U, record, 48U, 48U, NULL, &consumed, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
}

static void test_legacy_conversion_flags(void) {
    uint32_t flags = 0U;
    CHECK(lu_editor_bulk_legacy_conversion_flags(0U, 0U, &flags, NULL) == LU_OK);
    CHECK(flags == (LU_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                    LU_EDITOR_BULK_FLAG_DISABLE_PAYLOAD_COMPRESSION));
    CHECK(lu_editor_bulk_legacy_conversion_flags(LU_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB, 1U, &flags,
                                                 NULL) == LU_OK);
    CHECK(flags == (LU_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                    LU_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED |
                    LU_EDITOR_BULK_FLAG_LEGACY_KEY_WAS_GUID_DERIVED));
    CHECK(lu_editor_bulk_legacy_conversion_flags(0U, 0U, NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_editor_bulk_branches();
    test_legacy_conversion_flags();
    return GFailures == 0 ? 0 : 1;
}
