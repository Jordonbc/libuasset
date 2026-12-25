#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/api/c_abi_acceptance_fixture.h"

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum {
    MAX_UNRELATED_PAYLOAD = 256,
    MAX_EXPORT_PAYLOAD = 256,
    UNRELATED_OPAQUE_OFFSET = 26,
    BOOL_TAGS_OFFSET = 25,
    BOOL_TRUE_MASK = 0x10U,
    COUNT_VALUE_OFFSET = 58,
    SYNTH_BOOL_FLAG_OFFSET = BOOL_TAGS_OFFSET,
    SYNTH_COUNT_VALUE_OFFSET = 51,
    INT32_BYTES = 4
};

static unsigned GFailures;

static lu_package* open_fixture(const uint8_t* bytes, size_t size) {
    lu_open_options options;
    lu_error error = {0};
    lu_open_options_init(&options);
    options.verify_saved_hash = 0U;
    lu_package* package = lu_package_open_memory(bytes, size, &options, &error);
    if (package == NULL) {
        fprintf(stderr, "fixture open failed: %s\n", error.message);
    }
    return package;
}

static int string_equals(const lu_string* value, const char* expected) {
    const size_t expected_length = strlen(expected);
    return value->data != NULL && value->length == expected_length &&
           memcmp(value->data, expected, expected_length) == 0;
}

static void put_u32(uint8_t* out, uint32_t value, int swapped) {
    for (uint32_t i = 0U; i < 4U; ++i) {
        const uint32_t shift = swapped ? (3U - i) * 8U : i * 8U;
        out[i] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static void put_fname(uint8_t* out, size_t* pos, uint32_t index, int swapped) {
    put_u32(out + *pos, index, swapped);
    *pos += 4U;
    put_u32(out + *pos, 0U, swapped);
    *pos += 4U;
}

static void put_i32_bytes(uint8_t out[INT32_BYTES], int32_t value, int swapped) {
    put_u32(out, (uint32_t)value, swapped);
}

static int copy_payload(lu_package* package, uint32_t export_index, uint8_t out[MAX_EXPORT_PAYLOAD],
                        size_t* out_size) {
    const uint8_t* data = NULL;
    size_t size = 0U;
    lu_error error = {0};
    *out_size = 0U;
    CHECK(lu_package_get_export_payload(package, export_index, &data, &size, &error) == LU_OK);
    CHECK(data != NULL && size > 0U && size <= MAX_EXPORT_PAYLOAD);
    if (data == NULL || size == 0U || size > MAX_EXPORT_PAYLOAD) {
        return 0;
    }
    memcpy(out, data, size);
    *out_size = size;
    return 1;
}

static int payload_equal_except(const uint8_t* left, const uint8_t* right, size_t size,
                                size_t changed_offset, size_t changed_size) {
    for (size_t i = 0U; i < size; ++i) {
        if (i >= changed_offset && i < changed_offset + changed_size) {
            continue;
        }
        if (left[i] != right[i]) {
            return 0;
        }
    }
    return 1;
}

static uint8_t* write_package(lu_package* package, size_t* out_size) {
    lu_error error = {0};
    uint8_t* bytes = NULL;
    *out_size = 0U;
    if (lu_package_write_memory(package, NULL, &bytes, out_size, &error) != LU_OK) {
        fprintf(stderr, "write failed: %s\n", error.message);
        return NULL;
    }
    return bytes;
}

static void check_property_names(lu_package* package) {
    static const char* const GExport0Names[] = {"Enabled", "Id"};
    static const char* const GExport2Names[] = {"Caption", "Counter", "Reference", "Numbers"};
    lu_error error = {0};
    uint32_t count = 0U;

    CHECK(lu_package_property_count(package, 0U, &count, &error) == LU_OK);
    CHECK(count == 2U);
    CHECK(lu_package_property_count(package, 1U, &count, &error) == LU_OK);
    CHECK(count == 1U);
    CHECK(lu_package_property_count(package, 2U, &count, &error) == LU_OK);
    CHECK(count == 4U);

    /* Failed count queries leave the output sentinel unchanged. */
    count = 0xCAFEBABEU;
    CHECK(lu_package_property_count(package, 3U, &count, &error) != LU_OK);
    CHECK(count == 0xCAFEBABEU);

    for (uint32_t ordinal = 0U; ordinal < 2U; ++ordinal) {
        lu_string name = {0};
        CHECK(lu_package_get_property_name(package, 0U, ordinal, &name, &error) == LU_OK);
        CHECK(string_equals(&name, GExport0Names[ordinal]));
        lu_string_release(&name);
    }
    for (uint32_t ordinal = 0U; ordinal < 4U; ++ordinal) {
        lu_string name = {0};
        CHECK(lu_package_get_property_name(package, 2U, ordinal, &name, &error) == LU_OK);
        CHECK(string_equals(&name, GExport2Names[ordinal]));
        lu_string_release(&name);
    }
}

static void copy_unrelated_payload(lu_package* package, const uint8_t opaque[4],
                                   uint8_t out_payload[MAX_UNRELATED_PAYLOAD], size_t* out_size) {
    const uint8_t* payload = NULL;
    size_t payload_size = 0U;
    lu_error error = {0};

    *out_size = 0U;
    CHECK(lu_package_get_export_payload(package, 1U, &payload, &payload_size, &error) == LU_OK);
    CHECK(payload != NULL && payload_size > (size_t)UNRELATED_OPAQUE_OFFSET + 4U &&
          payload_size <= MAX_UNRELATED_PAYLOAD);
    if (payload == NULL || payload_size > MAX_UNRELATED_PAYLOAD) {
        return;
    }
    CHECK(memcmp(payload + UNRELATED_OPAQUE_OFFSET, opaque, 4U) == 0);
    memcpy(out_payload, payload, payload_size);
    *out_size = payload_size;
}

static void check_unrelated_payload(lu_package* package, const uint8_t opaque[4],
                                    const uint8_t expected[MAX_UNRELATED_PAYLOAD],
                                    size_t expected_size) {
    const uint8_t* payload = NULL;
    size_t payload_size = 0U;
    lu_error error = {0};

    CHECK(lu_package_get_export_payload(package, 1U, &payload, &payload_size, &error) == LU_OK);
    CHECK(payload != NULL && payload_size == expected_size && expected_size > 0U &&
          memcmp(payload, expected, expected_size) == 0);
    CHECK(payload != NULL && payload_size > (size_t)UNRELATED_OPAQUE_OFFSET + 4U &&
          memcmp(payload + UNRELATED_OPAQUE_OFFSET, opaque, 4U) == 0);
}

static void check_edits(lu_package* package, int swapped, uint8_t edited_bool[MAX_EXPORT_PAYLOAD],
                        size_t* edited_bool_size, uint8_t edited_int[MAX_EXPORT_PAYLOAD],
                        size_t* edited_int_size) {
    lu_error error = {0};
    uint8_t bool_value = 0xA5U;
    int32_t int_value = 0x13572468;
    uint8_t bool_before[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t int_before[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t after[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t expected_initial[INT32_BYTES] = {0};
    uint8_t expected_edited[INT32_BYTES] = {0};
    size_t size = 0U;

    CHECK(copy_payload(package, 0U, bool_before, &size) == 1);
    CHECK(size > (size_t)BOOL_TAGS_OFFSET &&
          (bool_before[BOOL_TAGS_OFFSET] & BOOL_TRUE_MASK) != 0U);
    CHECK(lu_package_get_property_bool(package, 0U, 0U, &bool_value, &error) == LU_OK);
    CHECK(bool_value == 1U);
    CHECK(lu_package_get_property_int32(package, 2U, 1U, &int_value, &error) == LU_OK);
    CHECK(int_value == 7);
    put_i32_bytes(expected_initial, 7, swapped);
    CHECK(copy_payload(package, 2U, int_before, edited_int_size) == 1);
    CHECK(*edited_int_size > COUNT_VALUE_OFFSET + INT32_BYTES &&
          memcmp(int_before + COUNT_VALUE_OFFSET, expected_initial, INT32_BYTES) == 0);

    CHECK(lu_package_set_property_bool(package, 0U, 0U, 0U, &error) == LU_OK);
    bool_value = 0xA5U;
    CHECK(lu_package_get_property_bool(package, 0U, 0U, &bool_value, &error) == LU_OK);
    CHECK(bool_value == 0U);
    CHECK(copy_payload(package, 0U, after, edited_bool_size) == 1);
    CHECK(*edited_bool_size == size && (after[BOOL_TAGS_OFFSET] & BOOL_TRUE_MASK) == 0U);
    CHECK(payload_equal_except(bool_before, after, size, BOOL_TAGS_OFFSET, 1U) == 1);
    CHECK((bool_before[BOOL_TAGS_OFFSET] & BOOL_TRUE_MASK) != 0U);
    CHECK((after[BOOL_TAGS_OFFSET] & BOOL_TRUE_MASK) == 0U);
    memcpy(edited_bool, after, size);

    CHECK(lu_package_set_property_int32(package, 2U, 1U, -12345, &error) == LU_OK);
    int_value = 0x13572468;
    CHECK(lu_package_get_property_int32(package, 2U, 1U, &int_value, &error) == LU_OK);
    CHECK(int_value == -12345);
    put_i32_bytes(expected_edited, -12345, swapped);
    CHECK(copy_payload(package, 2U, after, &size) == 1);
    CHECK(size == *edited_int_size);
    CHECK(memcmp(after + COUNT_VALUE_OFFSET, expected_edited, INT32_BYTES) == 0);
    CHECK(payload_equal_except(int_before, after, size, COUNT_VALUE_OFFSET, INT32_BYTES) == 1);
    memcpy(edited_int, after, size);

    /* An unchanged int32 write leaves the serialized export bytes identical. */
    CHECK(copy_payload(package, 2U, int_before, &size) == 1);
    CHECK(lu_package_set_property_int32(package, 2U, 1U, -12345, &error) == LU_OK);
    CHECK(copy_payload(package, 2U, after, &size) == 1);
    CHECK(size == *edited_int_size && memcmp(int_before, after, size) == 0);

    /* The later integer edit must preserve the preceding bool edit and its bit. */
    bool_value = 0xA5U;
    CHECK(lu_package_get_property_bool(package, 0U, 0U, &bool_value, &error) == LU_OK);
    CHECK(bool_value == 0U);
    CHECK(copy_payload(package, 0U, after, &size) == 1);
    CHECK(size == *edited_bool_size && memcmp(after, edited_bool, size) == 0);
    CHECK((after[BOOL_TAGS_OFFSET] & BOOL_TRUE_MASK) == 0U);
}

static void check_rejections(lu_package* package, const uint8_t opaque[4],
                             const uint8_t unrelated[MAX_UNRELATED_PAYLOAD],
                             size_t unrelated_size) {
    lu_error error = {0};
    uint8_t bool_value = 0xA5U;
    int32_t int_value = 0x13572468;
    size_t before_size = 0U;
    uint8_t* before = write_package(package, &before_size);
    CHECK(before != NULL && before_size > 0U);

    /* Wrong property types leave outputs unchanged. */
    CHECK(lu_package_get_property_bool(package, 2U, 1U, &bool_value, &error) != LU_OK);
    CHECK(bool_value == 0xA5U);
    int_value = 0x13572468;
    CHECK(lu_package_get_property_int32(package, 0U, 0U, &int_value, &error) != LU_OK);
    CHECK(int_value == 0x13572468);

    /* Wrong ordinals leave outputs unchanged. */
    bool_value = 0xA5U;
    CHECK(lu_package_get_property_bool(package, 0U, 2U, &bool_value, &error) != LU_OK);
    CHECK(bool_value == 0xA5U);
    int_value = 0x13572468;
    CHECK(lu_package_get_property_int32(package, 2U, 4U, &int_value, &error) != LU_OK);
    CHECK(int_value == 0x13572468);
    char sentinel_char = 'S';
    lu_string sentinel = {&sentinel_char, 91U};
    CHECK(lu_package_get_property_name(package, 2U, 4U, &sentinel, &error) != LU_OK);
    CHECK(sentinel.data == &sentinel_char && sentinel.length == 91U);

    /* Wrong type and ordinal edits must not modify the package. */
    CHECK(lu_package_set_property_bool(package, 2U, 1U, 1U, &error) != LU_OK);
    CHECK(lu_package_set_property_int32(package, 0U, 0U, 99, &error) != LU_OK);
    CHECK(lu_package_set_property_bool(package, 0U, 2U, 1U, &error) != LU_OK);
    CHECK(lu_package_set_property_int32(package, 2U, 4U, 99, &error) != LU_OK);

    size_t after_size = 0U;
    uint8_t* after = write_package(package, &after_size);
    CHECK(before != NULL && after != NULL && after_size == before_size &&
          memcmp(after, before, before_size) == 0);
    lu_buffer_release(after);
    lu_buffer_release(before);

    bool_value = 0xA5U;
    CHECK(lu_package_get_property_bool(package, 0U, 0U, &bool_value, &error) == LU_OK);
    CHECK(bool_value == 0U);
    int_value = 0x13572468;
    CHECK(lu_package_get_property_int32(package, 2U, 1U, &int_value, &error) == LU_OK);
    CHECK(int_value == -12345);
    check_unrelated_payload(package, opaque, unrelated, unrelated_size);
}

static void check_edited_bytes(lu_package* package, int swapped,
                               const uint8_t edited_bool[MAX_EXPORT_PAYLOAD], size_t bool_size,
                               const uint8_t edited_int[MAX_EXPORT_PAYLOAD], size_t int_size) {
    uint8_t payload[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t expected[INT32_BYTES] = {0};
    size_t size = 0U;

    CHECK(copy_payload(package, 0U, payload, &size) == 1);
    CHECK(size == bool_size && memcmp(payload, edited_bool, size) == 0);
    CHECK((payload[BOOL_TAGS_OFFSET] & BOOL_TRUE_MASK) == 0U);
    CHECK(copy_payload(package, 2U, payload, &size) == 1);
    CHECK(size == int_size && memcmp(payload, edited_int, size) == 0);
    put_i32_bytes(expected, -12345, swapped);
    CHECK(memcmp(payload + COUNT_VALUE_OFFSET, expected, INT32_BYTES) == 0);
}

static void run_workflow(int swapped) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    size_t script_end = 0U;
    uint8_t opaque[4] = {0};
    uint8_t unrelated[MAX_UNRELATED_PAYLOAD] = {0};
    size_t unrelated_size = 0U;
    uint8_t edited_bool[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t edited_int[MAX_EXPORT_PAYLOAD] = {0};
    size_t edited_bool_size = 0U;
    size_t edited_int_size = 0U;

    lu_test_build_c_abi_acceptance_package(swapped, &bytes, &size, &script_end, opaque);
    CHECK(bytes != NULL && size > 0U && script_end > 0U);
    if (bytes == NULL) {
        return;
    }
    lu_package* package = open_fixture(bytes, size);
    lu_buffer_release(bytes);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }

    check_property_names(package);
    copy_unrelated_payload(package, opaque, unrelated, &unrelated_size);
    check_edits(package, swapped, edited_bool, &edited_bool_size, edited_int, &edited_int_size);
    check_rejections(package, opaque, unrelated, unrelated_size);
    check_edited_bytes(package, swapped, edited_bool, edited_bool_size, edited_int,
                       edited_int_size);

    size_t wire_size = 0U;
    uint8_t* wire = write_package(package, &wire_size);
    CHECK(wire != NULL && wire_size > 0U);
    lu_package_release(package);
    if (wire == NULL || wire_size == 0U) {
        lu_buffer_release(wire);
        return;
    }

    lu_package* reopened = open_fixture(wire, wire_size);
    lu_buffer_release(wire);
    CHECK(reopened != NULL);
    if (reopened == NULL) {
        return;
    }
    check_property_names(reopened);
    uint8_t bool_value = 0xA5U;
    int32_t int_value = 0x13572468;
    lu_error error = {0};
    CHECK(lu_package_get_property_bool(reopened, 0U, 0U, &bool_value, &error) == LU_OK);
    CHECK(bool_value == 0U);
    CHECK(lu_package_get_property_int32(reopened, 2U, 1U, &int_value, &error) == LU_OK);
    CHECK(int_value == -12345);
    check_edited_bytes(reopened, swapped, edited_bool, edited_bool_size, edited_int,
                       edited_int_size);
    check_unrelated_payload(reopened, opaque, unrelated, unrelated_size);
    lu_package_release(reopened);
}

enum {
    SS_NONE = 0,
    SS_CORE,
    SS_PACKAGE,
    SS_CLASS,
    SS_OBJECT,
    SS_ENGINE,
    SS_ACTOR,
    SS_BOOL_PROPERTY,
    SS_INT_PROPERTY,
    SS_FLAG,
    SS_COUNTER,
    SS_TEST_ACTOR,
    SS_COUNT
};

static void append_tag_header(uint8_t* out, size_t* pos, uint32_t name, uint32_t type,
                              uint32_t size, uint8_t flags) {
    put_fname(out, pos, name, 0);
    put_fname(out, pos, type, 0);
    put_u32(out + *pos, 0U, 0);
    *pos += 4U;
    put_u32(out + *pos, size, 0);
    *pos += 4U;
    out[(*pos)++] = flags;
}

/** Builds a host-endian single-export package with BoolProperty ordinal 0 and
 * IntProperty ordinal 1 so two same-export edits can be verified together. */
static lu_package* build_same_export_package(void) {
    static const char* const GSimpleNames[] = {
        "None",      "/Script/CoreUObject", "Package",     "Class", "Object",  "/Script/Engine",
        "TestActor", "BoolProperty",        "IntProperty", "Flag",  "Counter", "TestActorObject"};
    uint8_t payload[MAX_EXPORT_PAYLOAD] = {0};
    size_t pos = 0U;
    uint8_t* bytes = NULL;
    size_t byte_size = 0U;
    lu_package* source = lu_package_create(NULL);
    lu_package* reopened = NULL;
    uint32_t index = 0U;
    lu_import_info import = {0};
    lu_export_info export_entry = {0};

    CHECK(source != NULL);
    if (source == NULL) {
        return NULL;
    }
    for (uint32_t i = 0U; i < (uint32_t)SS_COUNT; ++i) {
        if (lu_package_add_name(source, GSimpleNames[i], &index, NULL) != LU_OK || index != i) {
            lu_package_release(source);
            return NULL;
        }
    }
    import.class_package.index = SS_CORE;
    import.class_name.index = SS_PACKAGE;
    import.object_name.index = SS_CORE;
    import.outer_index = 0;
    CHECK(lu_package_add_import(source, &import, &index, NULL) == LU_OK && index == 0U);
    import.class_package.index = SS_CORE;
    import.class_name.index = SS_CLASS;
    import.object_name.index = SS_ACTOR;
    import.package_name.index = SS_ENGINE;
    import.has_package_name = 1U;
    CHECK(lu_package_add_import(source, &import, &index, NULL) == LU_OK && index == 1U);

    payload[pos++] = 0U; /* root class control byte */
    append_tag_header(payload, &pos, SS_FLAG, SS_BOOL_PROPERTY, 0U, 0x10U);
    append_tag_header(payload, &pos, SS_COUNTER, SS_INT_PROPERTY, 4U, 0U);
    put_u32(payload + pos, 7U, 0);
    pos += 4U;
    put_fname(payload, &pos, SS_NONE, 0);
    const int64_t script_end = (int64_t)pos;
    put_u32(payload + pos, 0U, 0); /* bHasGuid = false */
    pos += 4U;

    export_entry.class_index = -2;
    export_entry.object_name.index = SS_TEST_ACTOR;
    export_entry.first_export_dependency = -1;
    export_entry.has_script_offsets = 1U;
    export_entry.script_serialization_start_offset = 0;
    export_entry.script_serialization_end_offset = script_end;
    CHECK(lu_package_add_export(source, &export_entry, payload, pos, &index, NULL) == LU_OK);
    CHECK(lu_package_write_memory(source, NULL, &bytes, &byte_size, NULL) == LU_OK);
    lu_package_release(source);
    if (bytes == NULL || byte_size == 0U) {
        lu_buffer_release(bytes);
        return NULL;
    }
    reopened = open_fixture(bytes, byte_size);
    lu_buffer_release(bytes);
    return reopened;
}

static void run_same_export_two_ordinals(void) {
    lu_package* package = build_same_export_package();
    uint8_t before[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t edited_bool[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t edited_int[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t after[MAX_EXPORT_PAYLOAD] = {0};
    uint8_t expected[INT32_BYTES] = {0};
    uint8_t bool_value = 0xA5U;
    int32_t int_value = 0x13572468;
    uint32_t count = 0U;
    lu_string name = {0};
    lu_error error = {0};
    size_t bool_size = 0U;
    size_t int_size = 0U;
    size_t size = 0U;

    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    CHECK(lu_package_property_count(package, 0U, &count, &error) == LU_OK && count == 2U);
    CHECK(lu_package_get_property_name(package, 0U, 0U, &name, &error) == LU_OK &&
          string_equals(&name, "Flag"));
    lu_string_release(&name);
    name = (lu_string){0};
    CHECK(lu_package_get_property_name(package, 0U, 1U, &name, &error) == LU_OK &&
          string_equals(&name, "Counter"));
    lu_string_release(&name);
    CHECK(lu_package_get_property_bool(package, 0U, 0U, &bool_value, &error) == LU_OK &&
          bool_value == 1U);
    CHECK(lu_package_get_property_int32(package, 0U, 1U, &int_value, &error) == LU_OK &&
          int_value == 7);
    CHECK(copy_payload(package, 0U, before, &size) == 1);
    CHECK(size > (size_t)SYNTH_COUNT_VALUE_OFFSET + INT32_BYTES &&
          memcmp(before + SYNTH_COUNT_VALUE_OFFSET, (const uint8_t[INT32_BYTES]){7, 0, 0, 0},
                 INT32_BYTES) == 0);

    CHECK(lu_package_set_property_bool(package, 0U, 0U, 0U, &error) == LU_OK);
    CHECK(copy_payload(package, 0U, edited_bool, &bool_size) == 1);
    CHECK((before[SYNTH_BOOL_FLAG_OFFSET] & BOOL_TRUE_MASK) != 0U);
    CHECK((edited_bool[SYNTH_BOOL_FLAG_OFFSET] & BOOL_TRUE_MASK) == 0U);
    CHECK(payload_equal_except(before, edited_bool, size, SYNTH_BOOL_FLAG_OFFSET, 1U) == 1);

    CHECK(lu_package_set_property_int32(package, 0U, 1U, -12345, &error) == LU_OK);
    CHECK(copy_payload(package, 0U, edited_int, &int_size) == 1);
    put_i32_bytes(expected, -12345, 0);
    CHECK(int_size == bool_size &&
          memcmp(edited_int + SYNTH_COUNT_VALUE_OFFSET, expected, INT32_BYTES) == 0);
    CHECK(payload_equal_except(edited_bool, edited_int, int_size, SYNTH_COUNT_VALUE_OFFSET,
                               INT32_BYTES) == 1);

    /* Unchanged int32 write and the second ordinal edit preserve the first edit. */
    CHECK(lu_package_set_property_int32(package, 0U, 1U, -12345, &error) == LU_OK);
    CHECK(copy_payload(package, 0U, after, &size) == 1);
    CHECK(size == int_size && memcmp(after, edited_int, size) == 0);
    bool_value = 0xA5U;
    CHECK(lu_package_get_property_bool(package, 0U, 0U, &bool_value, &error) == LU_OK);
    CHECK(bool_value == 0U);

    size_t wire_size = 0U;
    uint8_t* wire = write_package(package, &wire_size);
    lu_package_release(package);
    CHECK(wire != NULL && wire_size > 0U);
    if (wire == NULL || wire_size == 0U) {
        lu_buffer_release(wire);
        return;
    }
    lu_package* reopened = open_fixture(wire, wire_size);
    lu_buffer_release(wire);
    CHECK(reopened != NULL);
    if (reopened == NULL) {
        return;
    }
    CHECK(lu_package_property_count(reopened, 0U, &count, &error) == LU_OK && count == 2U);
    bool_value = 0xA5U;
    int_value = 0x13572468;
    CHECK(lu_package_get_property_bool(reopened, 0U, 0U, &bool_value, &error) == LU_OK &&
          bool_value == 0U);
    CHECK(lu_package_get_property_int32(reopened, 0U, 1U, &int_value, &error) == LU_OK &&
          int_value == -12345);
    CHECK(copy_payload(reopened, 0U, after, &size) == 1);
    CHECK(size == int_size && memcmp(after, edited_int, size) == 0);
    CHECK((after[SYNTH_BOOL_FLAG_OFFSET] & BOOL_TRUE_MASK) == 0U);
    CHECK(memcmp(after + SYNTH_COUNT_VALUE_OFFSET, expected, INT32_BYTES) == 0);
    lu_package_release(reopened);
}

int main(void) {
    run_workflow(0);
    run_workflow(1);
    run_same_export_two_ordinals();
    if (GFailures != 0) {
        fprintf(stderr, "%u simple property workflow check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.package.simple_property_workflow\n");
    return 0;
}
