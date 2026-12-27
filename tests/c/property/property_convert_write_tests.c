// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_convert_write.h>
#include <libuasset/advanced/property/values.h>

#include <stdio.h>
#include <string.h>

#include "support/property/tagged_reconstruction_fixture.h"
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum { SIBLING_ORDINAL = 1, DEST_INT64_NAME = RE_NAME + 1, DEST_GUID_WORDS = 4 };
static const uint32_t GGuidWords[DEST_GUID_WORDS] = {0x01234567U, 0x12345678U, 0x23456789U,
                                                     0x34567890U};
static int GFailures;

static recon_bytes expected_export(const recon_bytes* first_value) {
    recon_bytes wire = {{0}, 0, 0};
    wire.data[wire.size++] = RE_ROOT_CONTROL;
    re_name(&wire, RE_TEXTS, 0);
    re_type(&wire, RE_ARRAY, RE_ARITY_ONE, 0);
    re_type(&wire, RE_NAME, RE_NO_CHILDREN, 0);
    re_word(&wire, (uint32_t)first_value->size, 0);
    wire.data[wire.size++] = RE_FLAG_STANDARD;
    memcpy(wire.data + wire.size, first_value->data, first_value->size);
    wire.size += first_value->size;
    re_name(&wire, RE_SIBLING, 0);
    re_type(&wire, DEST_INT64_NAME, RE_NO_CHILDREN, 0);
    re_word(&wire, 8U, 0);
    wire.data[wire.size++] = RE_FLAG_STANDARD;
    re_word(&wire, RE_SIBLING_BITS, 0);
    re_word(&wire, 0U, 0);
    re_name(&wire, RE_NONE, 0);
    wire.script_end = wire.size;
    re_word(&wire, RE_PRESENT, 0);
    for (uint32_t index = 0U; index < DEST_GUID_WORDS; ++index) {
        re_word(&wire, GGuidWords[index], 0);
    }
    return wire;
}

static void test_c_conversion_write(void) {
    const recon_bytes value = re_name_value(RE_ASSET, 0);
    const recon_bytes body = re_export(&value, 0, 1, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* source = uasset_package_create(NULL);
    uint8_t* bytes = NULL;
    size_t extent = 0U;
    uasset_package* package = NULL;
    CHECK(source != NULL);
    if (source == NULL)
        return;
    CHECK(re_add_exports(source, &body, NULL, 0U) == UASSET_OK);
    CHECK(uasset_package_write_memory(source, NULL, &bytes, &extent, NULL) == UASSET_OK);
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1U;
    package = uasset_package_open_memory(bytes, extent, &options, NULL);
    CHECK(package != NULL);
    uasset_package_release(source);
    uasset_buffer_release(bytes);
    if (package == NULL)
        return;

    uint32_t added = 0U;
    CHECK(uasset_package_add_name(package, "Int64Property", &added, NULL) == UASSET_OK &&
          added == DEST_INT64_NAME);
    uasset_object_property_frame frame;
    memset(&frame, 0, sizeof(frame));
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_export_properties(package, 0U, &frame, &list, NULL) == UASSET_OK);
    uasset_tagged_property_list_release(list);

    uasset_value_type_desc destination;
    memset(&destination, 0, sizeof(destination));
    destination.struct_size = sizeof(destination);
    destination.type_name = "Int64Property";

    uasset_property_value* converted = NULL;
    CHECK(uasset_package_convert_property_value(package, &frame.stream, SIBLING_ORDINAL,
                                                &destination, NULL, &converted,
                                                NULL) == UASSET_OK &&
          converted != NULL);
    uasset_property_value_release(converted);

    const uint8_t* payload = NULL;
    size_t payload_size = 0U;
    CHECK(uasset_package_get_export_payload(package, 0U, &payload, &payload_size, NULL) ==
          UASSET_OK);
    const recon_bytes want = expected_export(&value);
    if (payload_size != want.size || memcmp(payload, want.data, want.size) != 0) {
        fprintf(stderr, "actual=%zu expected=%zu\n", payload_size, want.size);
    }
    CHECK(payload_size == want.size && memcmp(payload, want.data, want.size) == 0);
    uasset_package_release(package);
}

int main(void) {
    test_c_conversion_write();
    if (GFailures != 0) {
        fprintf(stderr, "%d failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}
