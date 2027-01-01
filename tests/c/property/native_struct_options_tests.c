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

static size_t put_u32(uint8_t* out, size_t pos, uint32_t value) {
    out[pos] = (uint8_t)value;
    out[pos + 1U] = (uint8_t)(value >> 8U);
    out[pos + 2U] = (uint8_t)(value >> 16U);
    out[pos + 3U] = (uint8_t)(value >> 24U);
    return pos + 4U;
}

static size_t put_fstring(uint8_t* out, size_t pos, const char* text) {
    const size_t length = strlen(text);
    pos = put_u32(out, pos, (uint32_t)(length + 1U));
    memcpy(out + pos, text, length);
    pos += length;
    out[pos++] = 0U;
    return pos;
}

static void format_init(uasset_native_struct_format* format, uint32_t kind) {
    memset(format, 0, sizeof(*format));
    format->struct_size = (uint32_t)sizeof(*format);
    format->kind = kind;
    format->file_version_ue4 = 522;
    format->file_version_ue5 = 1018;
}

static void data_cache_options(void) {
    uint8_t wire[128];
    size_t pos = 0U;
    wire[pos++] = 1U;
    pos = put_fstring(wire, pos, "ClassPath");
    pos = put_fstring(wire, pos, "OuterPath");
    pos = put_u32(wire, pos, 3U);
    pos = put_u32(wire, pos, 1U);
    pos = put_u32(wire, pos, 0x12345678U);
    pos = put_u32(wire, pos, 2U);
    wire[pos++] = 0xAAU;
    wire[pos++] = 0xBBU;

    uasset_native_struct_format format;
    format_init(&format, UASSET_NATIVE_STRUCT_DATA_CACHE_DUPLICATED_OBJECT_DATA);
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, wire, pos, &decoded, NULL) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);

    uasset_native_struct_options options;
    memset(&options, 0, sizeof(options));
    options.struct_size = (uint32_t)sizeof(options);
    options.data_cache_latest_version = 1;
    options.property_bag_version = -1;
    CHECK(uasset_native_struct_decode_with_options(&format, &options, wire, pos, &decoded, NULL) ==
          UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.byte_values[0] == 1U && value.default_bits == 0x12345678U);
    CHECK(value.entry_count == 2U && value.entries[1].payload_size == 2U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode_with_options(&format, &options, &value, &encoded,
                                                   &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == pos && memcmp(encoded, wire, pos) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);
}

static void overridden_node_options(void) {
    /* root id [1,2], op 1, 1 child; child id [3,4], op 0, 0 children */
    uint8_t wire[] = {1U, 2U, 1U, 1U, 0U, 0U, 0U, 3U, 4U, 0U, 0U, 0U, 0U, 0U};
    uasset_native_struct_format format;
    format_init(&format, UASSET_NATIVE_STRUCT_OVERRIDDEN_PROPERTY_NODE);
    uasset_native_struct_options options;
    memset(&options, 0, sizeof(options));
    options.struct_size = (uint32_t)sizeof(options);
    options.overridden_node_id_size = 2;
    options.property_bag_version = -1;
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, wire, sizeof(wire), &decoded, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_native_struct_decode_with_options(&format, &options, wire, sizeof(wire), &decoded,
                                                   NULL) == UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.entry_count == 2U && value.entries[0].value_bits == 1U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode_with_options(&format, &options, &value, &encoded,
                                                   &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == sizeof(wire) && memcmp(encoded, wire, sizeof(wire)) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);
}

static void state_tree_inline(void) {
    uint8_t wire[9];
    wire[0] = 1U;
    size_t pos = put_u32(wire, 1U, 0xAAAAAAAAU);
    pos = put_u32(wire, pos, 0xBBBBBBBBU);
    uasset_native_struct_format format;
    format_init(&format, UASSET_NATIVE_STRUCT_STATE_TREE_TASKS_COMPLETION_STATUS);
    format.flags = UASSET_NATIVE_STRUCT_FLAG_STATE_TREE_TASKS_INLINE;
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, wire, pos, &decoded, NULL) == UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.byte_values[0] == 1U && value.entry_count == 2U && value.flags == 1U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&format, &value, &encoded, &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == pos && memcmp(encoded, wire, pos) == 0);
    uasset_buffer_release(encoded);
    // Mutation path: change a mask through the public value record.
    uasset_native_struct_entry adjusted[2];
    adjusted[0] = value.entries[0];
    adjusted[1] = value.entries[1];
    adjusted[0].value_bits = 0x12345678U;
    value.entries = adjusted;
    encoded = NULL;
    encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&format, &value, &encoded, &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == pos);
    CHECK(encoded != NULL && encoded[1] == 0x78U && encoded[2] == 0x56U && encoded[3] == 0x34U &&
          encoded[4] == 0x12U);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);
}

static void property_bag_empty(void) {
    uint8_t wire[] = {0U, 0U, 0U, 0U};
    uasset_native_struct_format format;
    format_init(&format, UASSET_NATIVE_STRUCT_INSTANCED_PROPERTY_BAG);
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, wire, sizeof(wire), &decoded, NULL) == UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.byte_values[0] == 0U && value.entry_count == 0U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&format, &value, &encoded, &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == sizeof(wire) && memcmp(encoded, wire, sizeof(wire)) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);
}

static void field_path_and_font_gates(void) {
    /* Historical ownerless FieldPath selected via option. */
    uint8_t path[20];
    size_t pos = put_u32(path, 0U, 1U);
    pos = put_u32(path, pos, 4U);
    pos = put_u32(path, pos, 0U);
    const size_t path_size = pos;
    uasset_native_struct_format format;
    format_init(&format, UASSET_NATIVE_STRUCT_FIELD_PATH);
    uasset_native_struct_options options;
    memset(&options, 0, sizeof(options));
    options.struct_size = (uint32_t)sizeof(options);
    options.property_bag_version = -1;
    options.flags = UASSET_NATIVE_STRUCT_OPTION_FIELD_PATH_HISTORICAL_OWNERLESS;
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, path, path_size, &decoded, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(uasset_native_struct_decode_with_options(&format, &options, path, path_size, &decoded,
                                                   NULL) == UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.entry_count == 1U && value.flags == 0U);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode_with_options(&format, &options, &value, &encoded,
                                                   &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == path_size && memcmp(encoded, path, path_size) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);

    /* FontData gate off reports unsupported_version. */
    uint8_t font[16];
    pos = put_u32(font, 0U, 1U);
    pos = put_u32(font, pos, (uint32_t)-4);
    font[pos++] = 2U;
    font[pos++] = 3U;
    pos = put_u32(font, pos, 7U);
    const size_t font_size = pos;
    format_init(&format, UASSET_NATIVE_STRUCT_FONT_DATA);
    options.flags = UASSET_NATIVE_STRUCT_OPTION_FONT_DATA_GATE_OFF;
    decoded = NULL;
    CHECK(uasset_native_struct_decode_with_options(&format, &options, font, font_size, &decoded,
                                                   NULL) == UASSET_ERROR_UNSUPPORTED_VERSION);
}

static void per_platform_frame_rate(void) {
    uint8_t wire[32];
    size_t pos = put_u32(wire, 0U, 0U);
    pos = put_u32(wire, pos, 30U);
    pos = put_u32(wire, pos, 1U);
    pos = put_u32(wire, pos, 1U);
    pos = put_u32(wire, pos, 5U);
    pos = put_u32(wire, pos, 0U);
    pos = put_u32(wire, pos, 24000U);
    pos = put_u32(wire, pos, 1001U);
    const size_t wire_size = pos;
    uasset_native_struct_format format;
    format_init(&format, UASSET_NATIVE_STRUCT_PER_PLATFORM_FRAME_RATE);
    uasset_native_struct* decoded = NULL;
    CHECK(uasset_native_struct_decode(&format, wire, wire_size, &decoded, NULL) == UASSET_OK);
    uasset_native_struct_value value;
    memset(&value, 0, sizeof(value));
    CHECK(uasset_native_struct_get_value(decoded, &value, NULL) == UASSET_OK);
    CHECK(value.cooked == 0U && value.entry_count == 1U);
    CHECK(value.default_bits == ((uint64_t)1U << 32U | 30U));
    CHECK(value.entries[0].value_bits == ((uint64_t)1001U << 32U | 24000U));
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_native_struct_encode(&format, &value, &encoded, &encoded_size, NULL) == UASSET_OK);
    CHECK(encoded_size == wire_size && memcmp(encoded, wire, wire_size) == 0);
    uasset_buffer_release(encoded);
    uasset_native_struct_release(decoded);
}

int main(void) {
    data_cache_options();
    overridden_node_options();
    state_tree_inline();
    property_bag_empty();
    field_path_and_font_gates();
    per_platform_frame_rate();
    return GFailures == 0 ? 0 : 1;
}
