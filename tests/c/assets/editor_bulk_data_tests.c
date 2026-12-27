// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>

#include <stdio.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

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
    uasset_editor_bulk_placement_info info;
    size_t consumed = 0U;

    build_editor_prefix(record, 0U, 100, 10);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 56U && info.branch == 6U && info.payload_at_offset_in_file == 1U &&
          info.offset_in_file == 100 && info.payload_size == 10);
    CHECK(info.requires_trailer_lookup == 0U && info.requires_external_source == 0U);

    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_classify(0U, record, 56U, 100U, &info, &consumed, NULL) == UASSET_OK);
    CHECK(info.branch == 5U && info.payload_at_offset_in_file == 1U);

    build_editor_prefix(record,
                        UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                            UASSET_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED,
                        200, 30);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == UASSET_OK);
    CHECK(info.branch == UASSET_EDITOR_BULK_BRANCH_LEGACY_REFERENCE &&
          info.legacy_file_is_compressed == 1U && info.offset_in_file == 200);

    build_editor_prefix(record, UASSET_EDITOR_BULK_FLAG_REFERENCES_WORKSPACE_DOMAIN, 300, 5);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == UASSET_OK);
    CHECK(info.branch == UASSET_EDITOR_BULK_BRANCH_WORKSPACE_REFERENCE &&
          info.requires_external_source == 1U);

    build_editor_prefix(record,
                        UASSET_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE |
                            UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE,
                        400, 8);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == UASSET_OK);
    CHECK(info.branch == UASSET_EDITOR_BULK_BRANCH_LEGACY_REFERENCE);

    build_editor_prefix(record, UASSET_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE, 400, 8);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_classify(0U, record, 56U, 56U, &info, &consumed, NULL) == UASSET_OK);
    CHECK(info.branch == UASSET_EDITOR_BULK_BRANCH_SIDECAR_LEGACY &&
          info.payload_at_offset_in_file == 1U);

    build_editor_prefix(record,
                        UASSET_EDITOR_BULK_FLAG_IS_VIRTUALIZED |
                            UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER,
                        0, 12);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_classify(0U, record, 48U, 48U, &info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 48U && info.branch == UASSET_EDITOR_BULK_BRANCH_TRAILER &&
          info.has_conflicting_trailer_virtualized_flags == 1U &&
          info.requires_trailer_lookup == 1U && info.has_offset_in_file == 0U);

    build_editor_prefix(record, UASSET_EDITOR_BULK_FLAG_IS_COOKED, 0, 1);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_editor_bulk_classify(0U, record, 48U, 48U, &info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 48U && info.branch == UASSET_EDITOR_BULK_BRANCH_VIRTUALIZED_OR_COOKED &&
          info.requires_external_source == 1U);

    memset(&info, 0x5A, sizeof(info));
    const uasset_editor_bulk_placement_info sentinel = info;
    consumed = 77U;
    CHECK(uasset_editor_bulk_classify(0U, record, 47U, 48U, &info, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          consumed == 77U && memcmp(&info, &sentinel, sizeof(info)) == 0);
    CHECK(uasset_editor_bulk_classify(0U, NULL, 0U, 0U, &info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_editor_bulk_classify(0U, record, 48U, 48U, NULL, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_legacy_conversion_flags(void) {
    uint32_t flags = 0U;
    CHECK(uasset_editor_bulk_legacy_conversion_flags(0U, 0U, &flags, NULL) == UASSET_OK);
    CHECK(flags == (UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                    UASSET_EDITOR_BULK_FLAG_DISABLE_PAYLOAD_COMPRESSION));
    CHECK(uasset_editor_bulk_legacy_conversion_flags(UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB, 1U,
                                                     &flags, NULL) == UASSET_OK);
    CHECK(flags == (UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                    UASSET_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED |
                    UASSET_EDITOR_BULK_FLAG_LEGACY_KEY_WAS_GUID_DERIVED));
    CHECK(uasset_editor_bulk_legacy_conversion_flags(0U, 0U, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_bulk_payload_borrow(void) {
    uint8_t payload[24];
    memset(payload, 0, sizeof(payload));
    le32(payload, UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD);
    le32(payload + 4U, 1U);
    le32(payload + 8U, 4U);
    le64(payload + 12U, 20U);
    payload[20] = 0xAAU;
    payload[21] = 0xBBU;
    payload[22] = 0xCCU;
    payload[23] = 0xDDU;

    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uint32_t name_index = 0U;
    CHECK(uasset_package_add_name(package, "BulkPayloadAsset", &name_index, NULL) == UASSET_OK);
    uasset_export_info export_info;
    memset(&export_info, 0, sizeof(export_info));
    int32_t class_index = 0;
    CHECK(uasset_test_add_object_class_import(package, &class_index, NULL) == UASSET_OK);
    export_info.class_index = class_index;
    export_info.object_name.index = 1;
    export_info.first_export_dependency = -1;
    uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package, &export_info, payload, sizeof(payload), &export_index,
                                    NULL) == UASSET_OK);

    uasset_bulk_record_info record;
    memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    record.element_count = 1;
    record.size_on_disk = 4;
    record.offset = 20;
    record.placement = UASSET_BULK_PLACEMENT_INLINE;
    const uint8_t* data = NULL;
    size_t size = 77U;
    CHECK(uasset_package_get_bulk_payload(package, export_index, &record, 0U, &data, &size, NULL) ==
          UASSET_OK);
    CHECK(data != NULL && size == 4U && data[0] == 0xAAU && data[1] == 0xBBU && data[2] == 0xCCU &&
          data[3] == 0xDDU);
    const uint8_t* export_data = NULL;
    size_t export_size = 0U;
    CHECK(uasset_package_get_export_payload(package, export_index, &export_data, &export_size,
                                            NULL) == UASSET_OK);
    CHECK(export_size == sizeof(payload) && data == export_data + 20U);

    record.size_on_disk = 0;
    data = payload;
    size = 77U;
    CHECK(uasset_package_get_bulk_payload(package, export_index, &record, 0U, &data, &size, NULL) ==
          UASSET_OK);
    CHECK(data == NULL && size == 0U);

    const uint8_t* const sentinel_data = payload;
    record.size_on_disk = 5;
    data = sentinel_data;
    size = 77U;
    CHECK(uasset_package_get_bulk_payload(package, export_index, &record, 0U, &data, &size, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          data == sentinel_data && size == 77U);
    record.size_on_disk = 4;
    record.flags =
        UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD | UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    CHECK(uasset_package_get_bulk_payload(package, export_index, &record, 0U, &data, &size, NULL) ==
              UASSET_ERROR_UNSUPPORTED_COMPRESSION &&
          data == sentinel_data && size == 77U);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE;
    CHECK(uasset_package_get_bulk_payload(package, export_index, &record, 0U, &data, &size, NULL) ==
              UASSET_ERROR_UNSUPPORTED_SEGMENT &&
          data == sentinel_data && size == 77U);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    CHECK(uasset_package_get_bulk_payload(package, export_index, &record, 0U, &data, &size, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          data == sentinel_data && size == 77U);
    CHECK(uasset_package_get_bulk_payload(package, export_index, &record, 0U, NULL, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_bulk_payload(package, export_index, &record, 0U, &data, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_bulk_payload(NULL, export_index, &record, 0U, &data, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_bulk_payload(package, export_index, NULL, 0U, &data, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_editor_bulk_branches();
    test_legacy_conversion_flags();
    test_bulk_payload_borrow();
    return GFailures == 0 ? 0 : 1;
}
