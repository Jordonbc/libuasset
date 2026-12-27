// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { MAX_PAYLOAD = 128 };

static int failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

static void put32(uint8_t* bytes, size_t* pos, uint32_t value) {
    unsigned index = 0U;
    for (index = 0U; index < 4U; ++index) {
        bytes[(*pos)++] = (uint8_t)((value >> (8U * index)) & 0xFFU);
    }
}

static void put_name(uint8_t* bytes, size_t* pos, uint32_t index) {
    put32(bytes, pos, index);
    put32(bytes, pos, 0U);
}

static void append_script(uint8_t* bytes, size_t* pos) {
    bytes[(*pos)++] = 0U;
    put_name(bytes, pos, 0U);
}

static void append_marker(uint8_t* bytes, size_t* pos, int has_guid) {
    put32(bytes, pos, has_guid ? 1U : 0U);
    if (has_guid) {
        put32(bytes, pos, 0x11223344U);
        put32(bytes, pos, 0x55667788U);
        put32(bytes, pos, 0x99AABBCCU);
        put32(bytes, pos, 0xDDEEFF00U);
    }
}

/* Builds a programmatic package (defaults to current UE5 with script offsets)
   with one export. class_package/class_name select the imported class. */
static uasset_package* make_package(const char* package_path, const char* class_name,
                                    int32_t class_index, const uint8_t* payload,
                                    size_t payload_size, int64_t script_start, int64_t script_end,
                                    uint32_t object_flags) {
    uint32_t index = 0U;
    const char* names[6] = {"None", "/Script/CoreUObject", "Package", "Class", "Asset", "Object"};
    uint32_t name_indices[6];
    size_t i = 0U;
    uint32_t path_index = 0U;
    uint32_t class_name_index = 0U;
    uasset_package* package = uasset_package_create(NULL);
    if (package == NULL) {
        return NULL;
    }
    for (i = 0U; i < 6U; ++i) {
        if (uasset_package_add_name(package, names[i], &name_indices[i], NULL) != UASSET_OK) {
            uasset_package_release(package);
            return NULL;
        }
    }
    if (uasset_package_add_name(package, package_path, &path_index, NULL) != UASSET_OK ||
        uasset_package_add_name(package, class_name, &class_name_index, NULL) != UASSET_OK) {
        uasset_package_release(package);
        return NULL;
    }
    {
        uasset_import_info import;
        memset(&import, 0, sizeof(import));
        import.class_package.index = (int32_t)name_indices[1];
        import.class_name.index = (int32_t)name_indices[2];
        import.object_name.index = (int32_t)path_index;
        if (uasset_package_add_import(package, &import, &index, NULL) != UASSET_OK || index != 0U) {
            uasset_package_release(package);
            return NULL;
        }
        import.class_name.index = (int32_t)name_indices[3];
        import.object_name.index = (int32_t)class_name_index;
        import.outer_index = -1;
        if (uasset_package_add_import(package, &import, &index, NULL) != UASSET_OK || index != 1U) {
            uasset_package_release(package);
            return NULL;
        }
    }
    {
        uasset_export_info entry;
        memset(&entry, 0, sizeof(entry));
        entry.class_index = class_index;
        entry.object_name.index =
            class_index == 0 ? (int32_t)name_indices[5] : (int32_t)name_indices[4];
        entry.first_export_dependency = -1;
        entry.object_flags = object_flags;
        entry.script_serialization_start_offset = script_start;
        entry.script_serialization_end_offset = script_end;
        if (uasset_package_add_export(package, &entry, payload, payload_size, &index, NULL) !=
                UASSET_OK ||
            index != 0U) {
            uasset_package_release(package);
            return NULL;
        }
    }
    return package;
}

static void test_decoded_and_opaque_tail(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    uasset_package* package;
    uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_MALFORMED;
    uasset_object_payload_info info;
    uasset_error detail;
    uasset_error error;

    append_script(payload, &pos);
    script_end = pos;
    append_marker(payload, &pos, 1);
    package =
        make_package("/Script/CoreUObject", "Object", -2, payload, pos, 0, (int64_t)script_end, 0U);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    memset(&info, 0, sizeof(info));
    memset(&detail, 0, sizeof(detail));
    CHECK(uasset_package_classify_export_payload(package, 0U, &state, &info, &detail, NULL) ==
          UASSET_OK);
    CHECK(state == UASSET_EXPORT_PAYLOAD_DECODED);
    CHECK(info.struct_size == sizeof(info) && info.native_tail_size == 0U &&
          info.payload_size == pos);
    CHECK(detail.message[0] == '\0' && detail.code == UASSET_OK);
    uasset_package_release(package);

    {
        uint8_t with_tail[MAX_PAYLOAD];
        size_t tail_pos = 0U;
        size_t tail_script_end = 0U;
        append_script(with_tail, &tail_pos);
        tail_script_end = tail_pos;
        append_marker(with_tail, &tail_pos, 1);
        with_tail[tail_pos++] = 0xAAU;
        with_tail[tail_pos++] = 0xBBU;
        package = make_package("/Script/CoreUObject", "Object", -2, with_tail, tail_pos, 0,
                               (int64_t)tail_script_end, 0U);
        CHECK(package != NULL);
        if (package == NULL) {
            return;
        }
        memset(&info, 0, sizeof(info));
        memset(&detail, 0, sizeof(detail));
        state = UASSET_EXPORT_PAYLOAD_MALFORMED;
        CHECK(uasset_package_classify_export_payload(package, 0U, &state, &info, &detail, NULL) ==
              UASSET_OK);
        CHECK(state == UASSET_EXPORT_PAYLOAD_DECODED_OPAQUE_TAIL);
        CHECK(info.native_tail_size == 2U);
        CHECK(detail.message[0] == '\0' && detail.code == UASSET_OK);
        uasset_package_release(package);
    }

    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_classify_export_payload(NULL, 0U, &state, NULL, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_classify_export_payload(NULL, 0U, NULL, NULL, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_classify_export_native_support(NULL, 0U, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_empty_payload(void) {
    uint8_t payload[1] = {0U};
    uasset_package* package =
        make_package("/Script/CoreUObject", "Object", -2, payload, 0U, 0, 0, 0U);
    uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_MALFORMED;
    uasset_error detail;
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    memset(&detail, 0, sizeof(detail));
    CHECK(uasset_package_classify_export_payload(package, 0U, &state, NULL, &detail, NULL) ==
          UASSET_OK);
    CHECK(state == UASSET_EXPORT_PAYLOAD_EMPTY);
    CHECK(detail.message[0] == '\0' && detail.code == UASSET_OK);
    uasset_package_release(package);
}

static void test_missing_context(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    uasset_package* package;
    uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_DECODED;
    uasset_error detail;
    append_script(payload, &pos);
    append_marker(payload, &pos, 0);
    package = make_package("/Script/CoreUObject", "Object", -2, payload, pos, 0, 0, 0U);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    memset(&detail, 0, sizeof(detail));
    CHECK(uasset_package_classify_export_payload(package, 0U, &state, NULL, &detail, NULL) ==
          UASSET_OK);
    CHECK(state == UASSET_EXPORT_PAYLOAD_MISSING_CONTEXT);
    CHECK(detail.message[0] != '\0' && detail.code != UASSET_OK);
    uasset_package_release(package);
}

static void test_malformed_payload(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    uasset_package* package;
    uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_DECODED;
    uasset_error detail;
    append_script(payload, &pos);
    script_end = pos;
    put32(payload, &pos, 2U); /* invalid lazy marker */
    package =
        make_package("/Script/CoreUObject", "Object", -2, payload, pos, 0, (int64_t)script_end, 0U);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    memset(&detail, 0, sizeof(detail));
    CHECK(uasset_package_classify_export_payload(package, 0U, &state, NULL, &detail, NULL) ==
          UASSET_OK);
    CHECK(state == UASSET_EXPORT_PAYLOAD_MALFORMED);
    CHECK(detail.message[0] != '\0' && detail.code != UASSET_OK);
    uasset_package_release(package);
}

static void test_native_support_classification(void) {
    /* A class-specific export with no verified native layout must report
       UNSUPPORTED_CLASS rather than being forced through a generic decoder. */
    {
        uint8_t payload[MAX_PAYLOAD];
        size_t pos = 0U;
        size_t script_end = 0U;
        uasset_package* package;
        uasset_export_native_support support = UASSET_EXPORT_NATIVE_SUPPORTED;
        append_script(payload, &pos);
        script_end = pos;
        append_marker(payload, &pos, 0);
        package = make_package("/Script/ControlRig", "ControlRigBlueprintGeneratedClass", -2,
                               payload, pos, 0, (int64_t)script_end, 0U);
        CHECK(package != NULL);
        if (package == NULL) {
            return;
        }
        CHECK(uasset_package_classify_export_native_support(package, 0U, &support, NULL) ==
              UASSET_OK);
        CHECK(support == UASSET_EXPORT_NATIVE_UNSUPPORTED_CLASS);
        uasset_package_release(package);
    }
    /* A CDO export is not the UStruct-family native frame. */
    {
        uint8_t payload[MAX_PAYLOAD];
        size_t pos = 0U;
        size_t script_end = 0U;
        uasset_package* package;
        uasset_export_native_support support = UASSET_EXPORT_NATIVE_SUPPORTED;
        append_script(payload, &pos);
        script_end = pos;
        package = make_package("/Script/CoreUObject", "Object", -2, payload, pos, 0,
                               (int64_t)script_end, 0x10U);
        CHECK(package != NULL);
        if (package == NULL) {
            return;
        }
        CHECK(uasset_package_classify_export_native_support(package, 0U, &support, NULL) ==
              UASSET_OK);
        CHECK(support == UASSET_EXPORT_NATIVE_WRONG_FRAME);
        uasset_package_release(package);
    }
}

int main(void) {
    test_decoded_and_opaque_tail();
    test_empty_payload();
    test_missing_context();
    test_malformed_payload();
    test_native_support_classification();
    if (failures != 0) {
        fprintf(stderr, "%d classification check(s) failed\n", failures);
        return 1;
    }
    return 0;
}
