#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/object_properties.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

static int failures;
enum { PREFIX = 3, INT_TAG = 25, NONE_BYTES = 8, CDO_FLAG = 0x10 };

static void le32(uint8_t* where, uint32_t word) {
    for (unsigned i = 0; i < 4; ++i) {
        where[i] = (uint8_t)(word >> (8U * i));
    }
}

static lu_package* save_reopen(lu_package* source) {
    lu_error error;
    uint8_t* serialized = NULL;
    size_t size = 0;
    if (lu_package_write_memory(source, NULL, &serialized, &size, &error) != LU_OK) {
        fprintf(stderr, "Could not serialize test package: %s\n", error.message);
        ++failures;
        return NULL;
    }
    lu_open_options options;
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    lu_package* opened = lu_package_open_memory(serialized, size, &options, &error);
    if (!opened) {
        fprintf(stderr, "Could not open test package: %s\n", error.message);
        ++failures;
    }
    lu_buffer_release(serialized);
    return opened;
}

static lu_package* fixture(const uint8_t* wire, size_t size, int64_t start, int64_t end,
                           uint32_t flags, int32_t class_index, uint32_t class_name,
                           uint32_t object_name, int local_class) {
    const char* names[] = {"None",   "/script/coreuobject", "Package",   "Class", "Object", "Asset",
                           "Health", "IntProperty",         "LocalClass"};
    lu_package* source = lu_package_create(NULL);
    lu_package* loaded = NULL;
    uint32_t index = 0;
    if (!source) {
        ++failures;
        return NULL;
    }
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        CHECK(lu_package_add_name(source, names[i], &index, NULL) == LU_OK && index == i);
    }
    lu_import_info import = {0};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    CHECK(lu_package_add_import(source, &import, &index, NULL) == LU_OK);
    import.class_name.index = (int32_t)class_name;
    import.outer_index = -1;
    import.object_name.index = (int32_t)object_name;
    CHECK(lu_package_add_import(source, &import, &index, NULL) == LU_OK);
    if (local_class) {
        lu_export_info type = {0};
        type.class_index = -2;
        type.object_name.index = 8;
        type.first_export_dependency = -1;
        CHECK(lu_package_add_export(source, &type, NULL, 0, &index, NULL) == LU_OK && index == 0);
    }
    lu_export_info export = {0};
    export.class_index = class_index;
    export.object_name.index = class_index == 0 ? 3 : 5;
    export.object_flags = flags;
    export.first_export_dependency = -1;
    export.script_serialization_start_offset = start;
    export.script_serialization_end_offset = end;
    CHECK(lu_package_add_export(source, &export, wire, size, &index, NULL) == LU_OK);
    loaded = save_reopen(source);
    lu_package_release(source);
    return loaded;
}

/* Modern root control operation + one IntProperty + the whole None FName.
 * The two control bytes and the opaque prefix/suffix must not become tags. */
static size_t modern_body(uint8_t* wire) {
    wire[0] = 0xa1;
    wire[1] = 0xb2;
    wire[2] = 0xc3;
    wire[PREFIX] = 0x02;
    wire[PREFIX + 1] = 0x03;
    uint8_t* tag = wire + PREFIX + 2;
    le32(tag, 6);
    le32(tag + 8, 7);
    le32(tag + 20, 4);
    le32(tag + INT_TAG, 0x12345678);
    return PREFIX + 2 + INT_TAG + 4 + NONE_BYTES;
}

static void round_trip(void) {
    uint8_t wire[96] = {0};
    const size_t end = modern_body(wire);
    const size_t native = end + 20;
    const size_t len = native + 2;
    le32(wire + end, 1);
    le32(wire + end + 4, 0x11223344);
    le32(wire + end + 8, 0x55667788);
    le32(wire + end + 12, 0x99aabbcc);
    le32(wire + end + 16, 0xddeeff00);
    wire[native] = 0xde;
    wire[native + 1] = 0xad;
    lu_package* p = fixture(wire, len, PREFIX, (int64_t)end, 0, -2, 3, 4, 0);
    if (!p) {
        return;
    }
    lu_object_property_frame frame = {0};
    lu_tagged_property_list* list = NULL;
    lu_error error;
    const lu_status status = lu_package_read_export_properties(p, 0, &frame, &list, &error);
    if (status != LU_OK) {
        fprintf(stderr, "Authoritative discovery failed: %s\n", error.message);
    }
    CHECK(status == LU_OK && list && lu_tagged_property_list_count(list) == 1);
    CHECK(frame.struct_size == sizeof(frame) && frame.stream.export_index == 0 &&
          frame.stream.class_stream == 1 && frame.stream.offset == PREFIX &&
          frame.stream.length == end - PREFIX && frame.native_tail_offset == native &&
          frame.has_lazy_guid_marker && frame.has_lazy_guid && !frame.is_class_default_object &&
          frame.lazy_guid_words[0] == 0x11223344 && frame.lazy_guid_words[3] == 0xddeeff00);
    lu_object_property_frame saved_frame = frame;
    lu_tagged_property_list* saved_list = list;
    CHECK(lu_package_read_export_properties(p, 99, &frame, &list, NULL) ==
              LU_ERROR_INVALID_ARGUMENT &&
          frame.stream.offset == saved_frame.stream.offset &&
          frame.native_tail_offset == saved_frame.native_tail_offset && list == saved_list);
    lu_tagged_property_info tag = {0};
    CHECK(lu_tagged_property_list_get(list, 0, &tag, NULL) == LU_OK &&
          tag.tag_offset == PREFIX + 2 && tag.value_offset == PREFIX + 2 + INT_TAG && tag.modern &&
          tag.has_value_bytes && tag.value_size == 4);
    lu_string name = {0};
    CHECK(lu_package_resolve_name(p, tag.name, &name, NULL) == LU_OK && name.data &&
          strcmp(name.data, "Health") == 0);
    lu_string_release(&name);
    lu_numeric_value value = {0};
    CHECK(lu_package_get_numeric_property(p, &frame.stream, 0, &value, NULL) == LU_OK &&
          value.kind == LU_NUMERIC_INT32 && value.value.i32 == 0x12345678);
    value.value.i32 = 0x01020304;
    CHECK(lu_package_set_numeric_property(p, &frame.stream, 0, &value, NULL) == LU_OK);
    lu_tagged_property_list_release(list);
    lu_package* reopened = save_reopen(p);
    lu_package_release(p);
    if (!reopened) {
        return;
    }
    list = NULL;
    CHECK(lu_package_read_export_properties(reopened, 0, &frame, &list, NULL) == LU_OK &&
          lu_tagged_property_list_count(list) == 1);
    const uint8_t* payload = NULL;
    size_t payload_size = 0;
    le32(wire + PREFIX + 2 + INT_TAG, 0x01020304);
    CHECK(lu_package_get_export_payload(reopened, 0, &payload, &payload_size, NULL) == LU_OK &&
          payload && payload_size == len && memcmp(payload, wire, len) == 0);
    lu_package_release(reopened);
    CHECK(lu_tagged_property_list_count(list) == 1);
    lu_tagged_property_list_release(list);
}

static void expect_outcome(lu_package* p, uint32_t index, lu_status expected, const char* reason,
                           int cdo, size_t tail, uint32_t count) {
    if (!p) {
        return;
    }
    lu_object_property_frame result;
    lu_tagged_property_list* snapshot = NULL;
    memset(&result, 0x7e, sizeof(result));
    uint8_t before[sizeof(result)];
    memcpy(before, &result, sizeof(before));
    lu_error error;
    lu_status status = lu_package_read_export_properties(p, index, &result, &snapshot, &error);
    if (status != expected || (reason && strstr(error.message, reason) == NULL)) {
        fprintf(stderr, "expected status %d (%s), got %d (%s)\n", (int)expected,
                reason ? reason : "success", (int)status, error.message);
        ++failures;
    }
    if (expected != LU_OK) {
        CHECK(error.code == status && memcmp(&result, before, sizeof(result)) == 0 &&
              snapshot == NULL);
    } else {
        CHECK(snapshot && lu_tagged_property_list_count(snapshot) == count &&
              result.native_tail_offset == tail && result.is_class_default_object == cdo &&
              result.has_lazy_guid_marker == !cdo && !result.has_lazy_guid);
    }
    lu_tagged_property_list_release(snapshot);
    lu_package_release(p);
}

static void boundaries(void) {
    uint8_t wire[96] = {0};
    size_t end = modern_body(wire);
    expect_outcome(fixture(wire, end + 4, 0, 0, 0, -2, 3, 4, 0), 0, LU_ERROR_UNSUPPORTED_OPERATION,
                   "no authoritative", 0, 0, 0);
    /* A nonzero empty range is now rejected at authoring and opening, before
     * discovery can run. See integration.c.export_script_span. */
    expect_outcome(fixture(wire, end + 4, PREFIX, (int64_t)end, 0, 0, 3, 4, 0), 0,
                   LU_ERROR_UNSUPPORTED_OPERATION, "Exact UClass", 0, 0, 0);
    expect_outcome(fixture(wire, end + 4, PREFIX, (int64_t)end, 0, -2, 3, 3, 0), 0,
                   LU_ERROR_UNSUPPORTED_OPERATION, "Exact UClass", 0, 0, 0);
    expect_outcome(fixture(wire, end + 4, PREFIX, (int64_t)end, 0, -2, 2, 4, 0), 0,
                   LU_ERROR_UNSUPPORTED_OPERATION, "class cannot be proven", 0, 0, 0);
    expect_outcome(fixture(wire, end + 4, PREFIX, (int64_t)end, 0, 1, 3, 3, 1), 1, LU_OK, NULL, 0,
                   end + 4, 1);
    expect_outcome(fixture(wire, end + 4, PREFIX, (int64_t)end, 0, -2, 3, 4, 0), 7,
                   LU_ERROR_INVALID_ARGUMENT, "Export index", 0, 0, 0);
    expect_outcome(fixture(wire, end, PREFIX, (int64_t)end, 0, -2, 3, 4, 0), 0,
                   LU_ERROR_MALFORMED_PROPERTY, "marker", 0, 0, 0);
    wire[end] = 2;
    expect_outcome(fixture(wire, end + 4, PREFIX, (int64_t)end, 0, -2, 3, 4, 0), 0,
                   LU_ERROR_MALFORMED_PROPERTY, "marker", 0, 0, 0);
    wire[end] = 1;
    expect_outcome(fixture(wire, end + 4, PREFIX, (int64_t)end, 0, -2, 3, 4, 0), 0,
                   LU_ERROR_MALFORMED_PROPERTY, "Truncated", 0, 0, 0);
    expect_outcome(fixture(wire, end + 20, PREFIX, (int64_t)end, 0, -2, 3, 4, 0), 0,
                   LU_ERROR_MALFORMED_PROPERTY, "zero", 0, 0, 0);
    wire[end] = 0x7f;
    expect_outcome(fixture(wire, end + 5, PREFIX, (int64_t)end + 1, 0, -2, 3, 4, 0), 0,
                   LU_ERROR_MALFORMED_PROPERTY, "does not end at None", 0, 0, 0);
    /* A CDO's opaque suffix may begin with bytes that are not an archive bool. */
    expect_outcome(fixture(wire, end + 1, PREFIX, (int64_t)end, CDO_FLAG, -2, 3, 4, 0), 0, LU_OK,
                   NULL, 1, end, 1);
    wire[PREFIX] = 0x80;
    wire[end] = 0;
    expect_outcome(fixture(wire, end + 4, PREFIX, (int64_t)end, 0, -2, 3, 4, 0), 0,
                   LU_ERROR_MALFORMED_PROPERTY, "Root class-control", 0, 0, 0);
    uint8_t empty[20] = {0};
    expect_outcome(fixture(empty, 13, 0, 9, 0, -2, 3, 4, 0), 0, LU_OK, NULL, 0, 13, 0);
    expect_outcome(fixture(empty, 13, 0, 8, 0, -2, 3, 4, 0), 0, LU_ERROR_MALFORMED_STRUCTURE, NULL,
                   0, 0, 0);
}

int main(void) {
    round_trip();
    boundaries();
    lu_object_property_frame frame = {0};
    lu_tagged_property_list* list = NULL;
    CHECK(lu_package_read_export_properties(NULL, 0, &frame, &list, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
