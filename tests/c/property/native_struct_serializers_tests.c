// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/native_structs.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #e);                                             \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void selection(void) {
    uasset_native_struct_selection_info info;
    CHECK(uasset_native_struct_select("FInstancedStruct", &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_INSTANCED_STRUCT);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER);
    CHECK(info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FTransform", &info, NULL) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_NONE);
}

static void per_platform_roundtrip(void) {
    const uint8_t wire[] = {
        0x00, 0x00, 0x00, 0x00,                         /* bCooked = false */
        0x2A, 0x00, 0x00, 0x00,                         /* Default = 42 */
        0x01, 0x00, 0x00, 0x00,                         /* one map entry */
        0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* FName(4, 0) */
        0x07, 0x00, 0x00, 0x00,                         /* value = 7 */
    };
    uasset_native_struct_format format;
    memset(&format, 0, sizeof(format));
    format.struct_size = (uint32_t)sizeof(format);
    format.kind = UASSET_NATIVE_STRUCT_PER_PLATFORM_INT;
    format.file_version_ue4 = 522;
    format.file_version_ue5 = 1018;
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, wire, sizeof(wire), &decoded, NULL) == UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.cooked == 0U);
    CHECK(value.default_bits == 42U);
    CHECK(value.entry_count == 1U);
    CHECK(value.entries != NULL && value.entries[0].name_key.index == 4);
    CHECK(value.entries[0].value_bits == 7U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&format, &value, &encoded, &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == sizeof(wire));
    CHECK(memcmp(encoded, wire, sizeof(wire)) == 0);
    uasset_buffer_release(encoded);
    size_t expected = 0U;
    CHECK(uasset_native_struct_wire_size(&format, &value, &expected, NULL) == UASSET_OK);
    CHECK(expected == sizeof(wire));
    uasset_native_struct_release(decoded);
}

int main(void) {
    selection();
    per_platform_roundtrip();
    return GFailures == 0 ? 0 : 1;
}
