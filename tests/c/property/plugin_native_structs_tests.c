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
    CHECK(uasset_native_struct_select("FPCGSourceDataContainer", &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_PCG_SOURCE_DATA_CONTAINER);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_SERIALIZER);
    CHECK(info.has_wire_codec == 1U);
    CHECK(uasset_native_struct_select("FStateTreeStateLink", &info, NULL) == UASSET_OK);
    CHECK(info.form == UASSET_NATIVE_STRUCT_FORM_ARCHIVE_FALLTHROUGH);
    CHECK(uasset_native_struct_select("FPerPlatformERigLogicFloatingPointType", &info, NULL) ==
          UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_STRUCT_PER_PLATFORM_INT);
}

static void node_id_roundtrip(void) {
    static const uint8_t wire[] = {0xCD, 0xAB};
    uasset_native_struct_format format;
    memset(&format, 0, sizeof(format));
    format.struct_size = (uint32_t)sizeof(format);
    format.kind = UASSET_NATIVE_STRUCT_UAF_NODE_ID;
    format.file_version_ue4 = 522;
    format.file_version_ue5 = 1018;
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, wire, sizeof(wire), &decoded, NULL) == UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.int_values[0] == 0xABCD);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&format, &value, &encoded, &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == sizeof(wire) && memcmp(encoded, wire, sizeof(wire)) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);
    // Trailing byte rejected.
    static const uint8_t trailing[] = {0xCD, 0xAB, 0x00};
    decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, trailing, sizeof(trailing), &decoded, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
}

static void latent_metadata_roundtrip(void) {
    /* FName(4, 2), uint16 7, bool32 true/false/true */
    static const uint8_t wire[] = {
        0x04, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x07, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    };
    uasset_native_struct_format format;
    memset(&format, 0, sizeof(format));
    format.struct_size = (uint32_t)sizeof(format);
    format.kind = UASSET_NATIVE_STRUCT_UAF_LATENT_PROPERTY_METADATA;
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, wire, sizeof(wire), &decoded, NULL) == UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.name_value.index == 4 && value.name_value.number == 2);
    CHECK(value.int_values[0] == 7);
    CHECK(value.byte_values[0] == 1U && value.byte_values[1] == 0U && value.byte_values[2] == 1U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&format, &value, &encoded, &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == sizeof(wire) && memcmp(encoded, wire, sizeof(wire)) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);
}

int main(void) {
    selection();
    node_id_roundtrip();
    latent_metadata_roundtrip();
    return GFailures == 0 ? 0 : 1;
}
