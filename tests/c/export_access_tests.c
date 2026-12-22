#include <libuasset/libuasset_object_payload.h>
#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_values.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_HEALTH,
    N_LABEL,
    N_INT_PROPERTY,
    N_STR_PROPERTY,
    N_EXPORT_A,
    N_EXPORT_B,
    N_COUNT
};

enum {
    PREFIX_A = 3,
    PREFIX_B = 1,
    MARKER_BYTES = 4,
    TAIL_A = 2,
    TAIL_B = 1,
    INT_VALUE_BYTES = 4,
    FSTRING_NUL_BYTES = 1,
    MAX_PAYLOAD = 256
};

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void put_u32(uint8_t* out, size_t* pos, uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        out[(*pos)++] = (uint8_t)((value >> (8U * index)) & 0xFFU);
    }
}

static void put_name(uint8_t* out, size_t* pos, uint32_t index, uint32_t number) {
    put_u32(out, pos, index);
    put_u32(out, pos, number);
}

static void append_int_tag(uint8_t* out, size_t* pos, uint32_t name_index, int32_t value) {
    put_name(out, pos, name_index, 0U);
    put_name(out, pos, N_INT_PROPERTY, 0U);
    put_u32(out, pos, 0U); /* type tree inner count */
    put_u32(out, pos, INT_VALUE_BYTES);
    out[(*pos)++] = 0U; /* tag flags */
    put_u32(out, pos, (uint32_t)value);
}

static size_t append_string_tag(uint8_t* out, size_t* pos, uint32_t name_index, const char* text) {
    const size_t length = strlen(text);
    const size_t value_size = 4U + length + FSTRING_NUL_BYTES;
    put_name(out, pos, name_index, 0U);
    put_name(out, pos, N_STR_PROPERTY, 0U);
    put_u32(out, pos, 0U);
    put_u32(out, pos, (uint32_t)value_size);
    out[(*pos)++] = 0U;
    put_u32(out, pos, (uint32_t)(length + 1U));
    memcpy(out + *pos, text, length + 1U);
    *pos += length + FSTRING_NUL_BYTES;
    return value_size;
}

static size_t build_script(uint8_t* payload, size_t start, int32_t int_value, const char* text) {
    size_t pos = start;
    payload[pos++] = 0U; /* root class-control byte */
    append_int_tag(payload, &pos, N_HEALTH, int_value);
    append_string_tag(payload, &pos, N_LABEL, text);
    put_name(payload, &pos, N_NONE, 0U);
    return pos - start;
}

static void append_marker(uint8_t* payload, size_t* pos) {
    put_u32(payload, pos, 0U); /* bHasGuid = false */
}

static lu_package* open_fixture(const uint8_t* payload_a, size_t size_a, int64_t start_a,
                                int64_t end_a, const uint8_t* payload_b, size_t size_b,
                                int64_t start_b, int64_t end_b, int include_a) {
    static const char* const names[N_COUNT] = {
        "None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
        "Health", "Label", "IntProperty", "StrProperty", "ExportA", "ExportB"
    };
    uint32_t name_indices[N_COUNT];
    uint32_t index = 0U;
    uint32_t export_index = 0U;
    lu_error error;
    lu_package* source = lu_package_create(NULL);
    lu_package* loaded = NULL;
    uint8_t* bytes = NULL;
    size_t byte_size = 0U;
    lu_open_options options;
    memset(&error, 0, sizeof(error));
    if (source == NULL) {
        return NULL;
    }
    for (uint32_t i = 0U; i < (uint32_t)N_COUNT; ++i) {
        if (lu_package_add_name(source, names[i], &index, NULL) != LU_OK || index != i) {
            lu_package_release(source);
            return NULL;
        }
        name_indices[i] = index;
    }
    {
        lu_import_info import;
        memset(&import, 0, sizeof(import));
        import.class_package.index = (int32_t)name_indices[N_CORE];
        import.class_name.index = (int32_t)name_indices[N_PACKAGE];
        import.object_name.index = (int32_t)name_indices[N_CORE];
        if (lu_package_add_import(source, &import, &index, NULL) != LU_OK || index != 0U) {
            lu_package_release(source);
            return NULL;
        }
        import.class_name.index = (int32_t)name_indices[N_CLASS];
        import.object_name.index = (int32_t)name_indices[N_OBJECT];
        import.outer_index = -1;
        if (lu_package_add_import(source, &import, &index, NULL) != LU_OK || index != 1U) {
            lu_package_release(source);
            return NULL;
        }
    }
    {
        lu_export_info entry;
        memset(&entry, 0, sizeof(entry));
        entry.class_index = -2;
        entry.first_export_dependency = -1;
        entry.object_name.index = (int32_t)name_indices[include_a ? N_EXPORT_A : N_EXPORT_B];
        entry.script_serialization_start_offset = include_a ? start_a : start_b;
        entry.script_serialization_end_offset = include_a ? end_a : end_b;
        if (lu_package_add_export(source, &entry, include_a ? payload_a : payload_b,
                                  include_a ? size_a : size_b, &export_index, NULL) != LU_OK ||
            export_index != 0U) {
            lu_package_release(source);
            return NULL;
        }
    }
    if (include_a) {
        lu_export_info entry;
        memset(&entry, 0, sizeof(entry));
        entry.class_index = -2;
        entry.first_export_dependency = -1;
        entry.object_name.index = (int32_t)name_indices[N_EXPORT_B];
        entry.script_serialization_start_offset = start_b;
        entry.script_serialization_end_offset = end_b;
        if (lu_package_add_export(source, &entry, payload_b, size_b, &export_index, NULL) !=
                LU_OK ||
            export_index != 1U) {
            lu_package_release(source);
            return NULL;
        }
    }
    if (lu_package_write_memory(source, NULL, &bytes, &byte_size, &error) != LU_OK) {
        fprintf(stderr, "fixture write failed: %s\n", error.message);
        lu_package_release(source);
        return NULL;
    }
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    loaded = lu_package_open_memory(bytes, byte_size, &options, &error);
    if (loaded == NULL) {
        fprintf(stderr, "fixture open failed: %s\n", error.message);
    }
    lu_buffer_release(bytes);
    lu_package_release(source);
    return loaded;
}

static int value_is_int(const lu_property_value* value, int32_t expected) {
    lu_value_node_info info;
    memset(&info, 0, sizeof(info));
    return lu_property_value_get_node(value, 0U, &info, NULL) == LU_OK &&
           info.kind == LU_VALUE_INT32 && info.numeric.value.i32 == expected;
}

static int value_is_string(const lu_property_value* value, const char* expected) {
    lu_string text = {0};
    const int ok = lu_property_value_get_string(value, 0U, &text, NULL) == LU_OK &&
                   text.data != NULL && text.length == strlen(expected) &&
                   memcmp(text.data, expected, text.length) == 0;
    lu_string_release(&text);
    return ok;
}

static void test_single_export_semantic_access(void) {
    uint8_t payload_a[MAX_PAYLOAD] = {0};
    uint8_t payload_b[MAX_PAYLOAD] = {0};
    size_t pos_a = 0U;
    size_t pos_b = 0U;
    size_t in_a = 0U;
    size_t in_b = 0U;
    int64_t start_a = 0;
    int64_t end_a = 0;
    int64_t start_b = 0;
    int64_t end_b = 0;
    lu_package* package = NULL;
    lu_object_payload* object = NULL;
    lu_object_payload_info object_info;
    lu_string class_path = {0};
    lu_object_property_frame frame_a = {0};
    lu_object_property_frame frame_b = {0};
    lu_tagged_property_list* list_a = NULL;
    lu_tagged_property_list* list_b = NULL;
    lu_property_value* value = NULL;
    lu_property_value* auto_value = NULL;
    lu_error error;

    memset(&error, 0, sizeof(error));
    payload_a[pos_a++] = 0xA1U;
    payload_a[pos_a++] = 0xB2U;
    payload_a[pos_a++] = 0xC3U;
    start_a = (int64_t)pos_a;
    in_a = build_script(payload_a, pos_a, 42, "Alpha");
    pos_a += in_a;
    end_a = (int64_t)pos_a;
    append_marker(payload_a, &pos_a);
    payload_a[pos_a++] = 0xDEU;
    payload_a[pos_a++] = 0xADU;

    payload_b[pos_b++] = 0x11U;
    start_b = (int64_t)pos_b;
    in_b = build_script(payload_b, pos_b, 7, "Beta");
    pos_b += in_b;
    end_b = (int64_t)pos_b;
    append_marker(payload_b, &pos_b);
    payload_b[pos_b++] = 0x5AU;

    package = open_fixture(payload_a, pos_a, start_a, end_a, payload_b, pos_b, start_b,
                           end_b, 1);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }

    /* Target export 1 alone: framing, property discovery and generic value decode agree. */
    CHECK(lu_package_decode_object_payload(package, 1U, &object, &error) == LU_OK &&
          object != NULL);
    if (object != NULL) {
        memset(&object_info, 0, sizeof(object_info));
        CHECK(lu_object_payload_get_info(object, &object_info, NULL) == LU_OK);
        CHECK(object_info.family == LU_OBJECT_PAYLOAD_OBJECT &&
              object_info.payload_size == pos_b && object_info.prefix_size == PREFIX_B &&
              object_info.script_offset == (uint64_t)start_b &&
              object_info.script_size == in_b &&
              object_info.marker_offset == (uint64_t)end_b &&
              object_info.marker_size == MARKER_BYTES &&
              object_info.native_tail_offset == (uint64_t)(end_b + MARKER_BYTES) &&
              object_info.native_tail_size == TAIL_B && object_info.has_script_block &&
              object_info.has_lazy_marker && !object_info.has_lazy_guid);
        CHECK(lu_object_payload_get_class_path(object, &class_path, NULL) == LU_OK &&
              class_path.data != NULL &&
              strcmp(class_path.data, "/Script/CoreUObject.Object") == 0);
        lu_string_release(&class_path);
        lu_object_payload_release(object);
    }
    CHECK(lu_package_read_export_properties(package, 1U, &frame_b, &list_b, &error) == LU_OK &&
          list_b != NULL);
    CHECK(frame_b.stream.export_index == 1U && frame_b.stream.class_stream == 1U &&
          frame_b.stream.offset == object_info.script_offset &&
          frame_b.stream.length == object_info.script_size &&
          frame_b.native_tail_offset == object_info.native_tail_offset &&
          frame_b.has_lazy_guid_marker == 1U && frame_b.has_lazy_guid == 0U);
    CHECK(lu_tagged_property_list_count(list_b) == 2U);
    CHECK(lu_package_decode_property_value(package, &frame_b.stream, 0U, &value, &error) ==
              LU_OK &&
          value != NULL && value_is_int(value, 7));
    lu_property_value_release(value);
    value = NULL;
    CHECK(lu_package_decode_property_value(package, &frame_b.stream, 1U, &value, &error) ==
              LU_OK &&
          value != NULL && value_is_string(value, "Beta"));
    lu_property_value_release(value);
    value = NULL;
    CHECK(lu_package_decode_export_property_value(package, 1U, 0U, &auto_value, &error) ==
              LU_OK &&
          auto_value != NULL && value_is_int(auto_value, 7));
    lu_property_value_release(auto_value);
    auto_value = NULL;
    CHECK(lu_package_decode_export_property_value(package, 1U, 1U, &auto_value, &error) ==
              LU_OK &&
          auto_value != NULL && value_is_string(auto_value, "Beta"));
    lu_property_value_release(auto_value);
    auto_value = NULL;

    /* Export 0 remains independently accessible with its own offsets and values. */
    CHECK(lu_package_read_export_properties(package, 0U, &frame_a, &list_a, &error) == LU_OK &&
          list_a != NULL && lu_tagged_property_list_count(list_a) == 2U);
    CHECK(frame_a.stream.export_index == 0U && frame_a.stream.offset == (uint64_t)start_a &&
          frame_a.stream.length == in_a && frame_a.native_tail_offset ==
              (uint64_t)(end_a + MARKER_BYTES));
    CHECK(lu_package_decode_export_property_value(package, 0U, 0U, &value, &error) == LU_OK &&
          value != NULL && value_is_int(value, 42));
    lu_property_value_release(value);
    value = NULL;
    CHECK(lu_package_decode_export_property_value(package, 0U, 1U, &value, &error) == LU_OK &&
          value != NULL && value_is_string(value, "Alpha"));
    lu_property_value_release(value);
    value = NULL;

    /* Borrowed raw export views remain exact and unmodified by semantic reads. */
    {
        const uint8_t* raw = NULL;
        size_t raw_size = 0U;
        CHECK(lu_package_get_export_payload(package, 0U, &raw, &raw_size, NULL) == LU_OK &&
              raw != NULL && raw_size == pos_a && memcmp(raw, payload_a, pos_a) == 0);
        raw = NULL;
        raw_size = 0U;
        CHECK(lu_package_get_export_payload(package, 1U, &raw, &raw_size, NULL) == LU_OK &&
              raw != NULL && raw_size == pos_b && memcmp(raw, payload_b, pos_b) == 0);
    }

    /* Out-of-range selection leaves outputs unchanged. */
    {
        lu_object_payload* object_sentinel = (lu_object_payload*)(uintptr_t)1U;
        lu_tagged_property_list* list_sentinel = (lu_tagged_property_list*)(uintptr_t)1U;
        lu_property_value* value_sentinel = (lu_property_value*)(uintptr_t)1U;
        CHECK(lu_package_decode_object_payload(package, 2U, &object_sentinel, NULL) ==
                  LU_ERROR_INVALID_ARGUMENT &&
              object_sentinel == (lu_object_payload*)(uintptr_t)1U);
        CHECK(lu_package_read_export_properties(package, 2U, &frame_b, &list_sentinel, NULL) ==
                  LU_ERROR_INVALID_ARGUMENT &&
              list_sentinel == (lu_tagged_property_list*)(uintptr_t)1U);
        CHECK(lu_package_decode_export_property_value(package, 1U, 2U, &value_sentinel, NULL) ==
                  LU_ERROR_INVALID_ARGUMENT &&
              value_sentinel == (lu_property_value*)(uintptr_t)1U);
    }

    lu_tagged_property_list_release(list_a);
    lu_tagged_property_list_release(list_b);
    lu_package_release(package);
}

static void test_malformed_sibling_selective_access(void) {
    uint8_t bad_payload[8] = {0x00U, 0xFFU, 0xEEU, 0xDDU, 0xCCU, 0xBBU, 0xAAU, 0x99U};
    uint8_t payload_b[MAX_PAYLOAD] = {0};
    size_t pos_b = 0U;
    size_t in_b = 0U;
    int64_t start_b = 0;
    int64_t end_b = 0;
    lu_package* package = NULL;
    lu_object_payload* object = NULL;
    lu_object_payload_info info;
    lu_object_property_frame frame = {0};
    lu_tagged_property_list* list = NULL;
    lu_property_value* value = NULL;
    lu_error error;

    memset(&error, 0, sizeof(error));
    payload_b[pos_b++] = 0x11U;
    start_b = (int64_t)pos_b;
    in_b = build_script(payload_b, pos_b, 9, "Gamma");
    pos_b += in_b;
    end_b = (int64_t)pos_b;
    append_marker(payload_b, &pos_b);
    payload_b[pos_b++] = 0x5AU;

    /* Export 0 is malformed on disk; opening must not parse it eagerly. */
    package = open_fixture(bad_payload, sizeof(bad_payload), 0, 4, payload_b, pos_b, start_b,
                           end_b, 1);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    /* Export 0 fails cleanly while export 1 stays independently accessible. */
    CHECK(lu_package_decode_object_payload(package, 0U, &object, &error) != LU_OK &&
          object == NULL);
    {
        lu_object_payload* sentinel = (lu_object_payload*)(uintptr_t)1U;
        lu_property_value* value_sentinel = (lu_property_value*)(uintptr_t)1U;
        CHECK(lu_package_decode_object_payload(package, 0U, &sentinel, &error) != LU_OK &&
              sentinel == (lu_object_payload*)(uintptr_t)1U);
        CHECK(lu_package_decode_export_property_value(package, 0U, 0U, &value_sentinel, &error) !=
                  LU_OK &&
              value_sentinel == (lu_property_value*)(uintptr_t)1U);
    }
    CHECK(lu_package_read_export_properties(package, 0U, &frame, &list, &error) != LU_OK &&
          list == NULL);
    CHECK(lu_package_decode_object_payload(package, 1U, &object, &error) == LU_OK &&
          object != NULL);
    memset(&info, 0, sizeof(info));
    CHECK(lu_object_payload_get_info(object, &info, NULL) == LU_OK);
    CHECK(info.script_offset == (uint64_t)start_b && info.script_size == in_b &&
          info.native_tail_offset == (uint64_t)(end_b + MARKER_BYTES));
    lu_object_payload_release(object);
    object = NULL;
    CHECK(lu_package_read_export_properties(package, 1U, &frame, &list, &error) == LU_OK &&
          list != NULL && lu_tagged_property_list_count(list) == 2U);
    CHECK(lu_package_decode_export_property_value(package, 1U, 0U, &value, &error) == LU_OK &&
          value != NULL && value_is_int(value, 9));
    lu_property_value_release(value);
    value = NULL;
    CHECK(lu_package_decode_export_property_value(package, 1U, 1U, &value, &error) == LU_OK &&
          value != NULL && value_is_string(value, "Gamma"));
    lu_property_value_release(value);
    lu_tagged_property_list_release(list);
    lu_package_release(package);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_single_export_semantic_access();
    test_malformed_sibling_selective_access();
    return GFailures == 0 ? 0 : 1;
}
