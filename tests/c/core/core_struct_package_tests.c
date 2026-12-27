// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/core_struct.h>
#include <stdio.h>
#include <string.h>

#define REQUIRE(condition)                                                                         \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s (%s)\n", __LINE__, #condition, e.message);                \
            failed = 1;                                                                            \
            goto cleanup;                                                                          \
        }                                                                                          \
    } while (0)

/** Simulates an application that knows where its native color sits in an
 * export. Preserve the surrounding unknown bytes across edit, write and reopen. */
int main(void) {
    const char* names[] = {"None",   "/Script/CoreUObject", "Package", "Class",
                           "Object", "ColorFixture"};
    const uint8_t original[] = {0x3c, 0x13, 0x02, 0x21, 0x80, 0x7c};
    const uint8_t expected[] = {0x3c, 0x80, 0x91, 0x7f, 0x04, 0x7c};
    uint8_t edited[sizeof(original)];
    const uint8_t* payload = NULL;
    uint8_t* bytes = NULL;
    size_t bytes_len = 0, payload_len = 0;
    uint32_t index = 0;
    uasset_error e;
    uasset_package* p = uasset_package_create(&e);
    uasset_import_info imp = {0};
    uasset_export_info exp = {0};
    uasset_core_struct_value value;
    int failed = 0;
    REQUIRE(p != NULL);
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        REQUIRE(uasset_package_add_name(p, names[i], &index, &e) == UASSET_OK && index == i);
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    REQUIRE(uasset_package_add_import(p, &imp, &index, &e) == UASSET_OK && index == 0);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    REQUIRE(uasset_package_add_import(p, &imp, &index, &e) == UASSET_OK && index == 1);
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    REQUIRE(uasset_package_add_export(p, &exp, original, sizeof(original), &index, &e) ==
                UASSET_OK &&
            index == 0);
    REQUIRE(uasset_package_write_memory(p, NULL, &bytes, &bytes_len, &e) == UASSET_OK);
    uasset_package_release(p);
    p = uasset_package_open_memory(bytes, bytes_len, NULL, &e);
    uasset_buffer_release(bytes);
    bytes = NULL;
    REQUIRE(p != NULL);
    REQUIRE(uasset_package_get_export_payload(p, 0, &payload, &payload_len, &e) == UASSET_OK &&
            payload_len == sizeof(original) && !memcmp(payload, original, payload_len));
    REQUIRE(uasset_core_struct_decode(UASSET_CORE_COLOR, 0, payload + 1, 4, &value, &e) ==
                UASSET_OK &&
            value.value.packed_color == UINT32_C(0x80210213));
    memcpy(edited, payload, payload_len);
    value.value.packed_color = UINT32_C(0x047f9180);
    REQUIRE(uasset_core_struct_encode(&value, 0, edited + 1, 4, &e) == UASSET_OK);
    REQUIRE(uasset_package_set_export_payload(p, 0, edited, sizeof(edited), 0, 0, &e) == UASSET_OK);
    REQUIRE(uasset_package_write_memory(p, NULL, &bytes, &bytes_len, &e) == UASSET_OK);
    uasset_package_release(p);
    p = uasset_package_open_memory(bytes, bytes_len, NULL, &e);
    REQUIRE(p != NULL);
    REQUIRE(uasset_package_get_export_payload(p, 0, &payload, &payload_len, &e) == UASSET_OK &&
            payload_len == sizeof(expected) && !memcmp(payload, expected, payload_len));
cleanup:
    uasset_buffer_release(bytes);
    uasset_package_release(p);
    return failed;
}
