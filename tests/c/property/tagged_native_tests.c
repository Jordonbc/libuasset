#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/property/tagged_native.h>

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

enum {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_EXPORT,
    N_STRUCT_PROPERTY,
    N_VECTOR,
    N_VECTOR3F,
    N_QUAT,
    N_QUAT4F,
    N_MATRIX,
    N_MATRIX44F,
    N_BOX,
    N_BOX3F,
    N_FIRST_FIELD,
    N_V3F_FIELD,
    N_Q_FIELD,
    N_Q4F_FIELD,
    N_M_FIELD,
    N_M44F_FIELD,
    N_B_FIELD,
    N_B3F_FIELD,
    N_EXTRA,
    N_OPAQUE,
    N_WRONG_OWNER,
    N_CUSTOM_GUID,
    N_FIXED_GUID,
    N_FIXED_COLOR,
    N_FIXED_DATETIME,
    N_FIXED_TIMESPAN,
    N_FIXED_FRAME_NUMBER,
    N_COUNT
};
static const char* const GNames[N_COUNT] = {"None",
                                            "/Script/CoreUObject",
                                            "Package",
                                            "Class",
                                            "Object",
                                            "NativeTagFixture",
                                            "StructProperty",
                                            "Vector",
                                            "Vector3f",
                                            "Quat",
                                            "Quat4f",
                                            "Matrix",
                                            "Matrix44f",
                                            "Box",
                                            "Box3f",
                                            "LargeVector",
                                            "SmallVector",
                                            "LargeQuat",
                                            "SmallQuat",
                                            "LargeMatrix",
                                            "SmallMatrix",
                                            "LargeBox",
                                            "SmallBox",
                                            "Neighbor",
                                            "OpaqueProperty",
                                            "/Script/CoreUObjectClone",
                                            "11223344-5566-7788-99AA-BBCCDDEEFF00",
                                            "Guid",
                                            "Color",
                                            "DateTime",
                                            "Timespan",
                                            "FrameNumber"};

enum {
    PROPERTY_GUID = 0x02,
    NATIVE = 0x08,
    SKIP = 0x20,
    UNKNOWN_FLAGS = 0x80,
    MAX_PAYLOAD = 1100,
    MAX_VALUE = 128,
    FIRST_NATIVE = 1,
    BOX_IS_VALID = 0xa5
};
enum scenario {
    WELL_FORMED,
    WRONG_NAMESPACE,
    CUSTOM_STRUCT_GUID,
    TAGGED_INSTEAD_OF_NATIVE,
    NATIVE_WRONG_WIDTH,
    SKIPPED_VALUE,
    UNKNOWN_NEIGHBOR_FLAG
};

struct kind {
    uint32_t name;
    uint32_t stored_kind;
    uint32_t width;
    uint32_t bytes;
    int is_geometry;
    int is_box;
};
static const struct kind GKinds[] = {
    {N_VECTOR, UASSET_FLOAT_STRUCT_VECTOR, UASSET_FLOAT_STRUCT_BINARY64, 24, 0, 0},
    {N_VECTOR3F, UASSET_FLOAT_STRUCT_VECTOR3F, UASSET_FLOAT_STRUCT_BINARY32, 12, 0, 0},
    {N_QUAT, UASSET_FLOAT_STRUCT_QUAT, UASSET_FLOAT_STRUCT_BINARY64, 32, 0, 0},
    {N_QUAT4F, UASSET_FLOAT_STRUCT_QUAT4F, UASSET_FLOAT_STRUCT_BINARY32, 16, 0, 0},
    {N_MATRIX, UASSET_NATIVE_MATRIX, UASSET_FLOAT_STRUCT_BINARY64, 128, 1, 0},
    {N_MATRIX44F, UASSET_NATIVE_MATRIX44F, UASSET_FLOAT_STRUCT_BINARY32, 64, 1, 0},
    {N_BOX, UASSET_NATIVE_BOX, UASSET_FLOAT_STRUCT_BINARY64, 49, 1, 1},
    {N_BOX3F, UASSET_NATIVE_BOX3F, UASSET_FLOAT_STRUCT_BINARY32, 25, 1, 1}};
enum {
    KIND_COUNT = sizeof(GKinds) / sizeof(GKinds[0]),
    BOX_ORDINAL = FIRST_NATIVE + KIND_COUNT - 2
};
static const uint8_t GGuid[] = {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0};
static const uint8_t GOpaque[] = {0x66, 0x77, 0x88};

struct fixture {
    uint8_t bytes[MAX_PAYLOAD];
    size_t script_start;
    size_t script_end;
    size_t payload_size;
    size_t field_offset[KIND_COUNT];
};

/** Independent little-endian packed scalar/name/type tree construction. */
static void word(uint8_t* p, size_t* at, uint64_t value, size_t width) {
    for (size_t i = 0; i < width; ++i)
        p[(*at)++] = (uint8_t)(value >> (8 * i));
}

static void name(uint8_t* p, size_t* at, uint32_t index) {
    word(p, at, index, 4);
    word(p, at, 0, 4);
}

static void node(uint8_t* p, size_t* at, uint32_t index, uint32_t children) {
    name(p, at, index);
    word(p, at, children, 4);
}

static size_t tag(uint8_t* p, size_t* at, uint32_t field, uint32_t type, uint32_t owner,
                  uint8_t flags, const uint8_t* value, size_t size, int custom_guid) {
    name(p, at, field);
    if (type == N_OPAQUE)
        node(p, at, type, 0);
    else {
        node(p, at, N_STRUCT_PROPERTY, custom_guid ? 2 : 1);
        node(p, at, type, 1);
        node(p, at, owner, 0);
        if (custom_guid)
            node(p, at, N_CUSTOM_GUID, 0);
    }
    word(p, at, size, 4);
    p[(*at)++] = flags;
    if (flags & PROPERTY_GUID) {
        memcpy(p + *at, GGuid, sizeof(GGuid));
        *at += sizeof(GGuid);
    }
    const size_t offset = *at;
    if (size != 0) {
        memcpy(p + *at, value, size);
        *at += size;
    }
    return offset;
}

static struct fixture make_fixture(enum scenario mode) {
    struct fixture f = {0};
    size_t at = 0;
    f.bytes[at++] = 0xdb;
    f.script_start = at;
    f.bytes[at++] = 0; /* root class-control byte */
    tag(f.bytes, &at, N_EXTRA, N_OPAQUE, N_CORE, mode == UNKNOWN_NEIGHBOR_FLAG ? UNKNOWN_FLAGS : 0,
        GOpaque, sizeof(GOpaque), 0);
    for (size_t i = 0; i < KIND_COUNT; ++i) {
        const struct kind* k = &GKinds[i];
        uint8_t value[MAX_VALUE] = {0};
        size_t value_offset = 0;
        word(value, &value_offset,
             k->width == UASSET_FLOAT_STRUCT_BINARY32 ? UINT64_C(0x3f800000)
                                                  : UINT64_C(0x3ff0000000000000),
             k->width);
        if (k->is_box)
            value[k->bytes - 1] = BOX_IS_VALID;
        const uint32_t owner = i == 0 && mode == WRONG_NAMESPACE ? N_WRONG_OWNER : N_CORE;
        uint8_t flags = NATIVE | PROPERTY_GUID;
        uint32_t bytes = k->bytes;
        if (i == 0 && mode == TAGGED_INSTEAD_OF_NATIVE)
            flags = PROPERTY_GUID;
        if (i == 0 && mode == NATIVE_WRONG_WIDTH)
            bytes /= 2;
        if (i == 0 && mode == SKIPPED_VALUE) {
            flags = SKIP;
            bytes = 0;
        }
        f.field_offset[i] = tag(f.bytes, &at, N_FIRST_FIELD + (uint32_t)i, k->name, owner, flags,
                                value, bytes, i == 0 && mode == CUSTOM_STRUCT_GUID);
    }
    name(f.bytes, &at, N_NONE);
    f.script_end = at;
    word(f.bytes, &at, 1, 4);
    memcpy(f.bytes + at, GGuid, sizeof(GGuid)); /* lazy UObject GUID outside script */
    at += sizeof(GGuid);
    f.bytes[at++] = 0xaf; /* opaque native tail */
    f.payload_size = at;
    return f;
}

struct fixed_kind {
    uint32_t name;
    uint32_t kind;
    size_t size;
};

static const struct fixed_kind GFixed[] = {
    {N_FIXED_GUID, UASSET_CORE_GUID, 16},
    {N_FIXED_COLOR, UASSET_CORE_COLOR, 4},
    {N_FIXED_DATETIME, UASSET_CORE_DATETIME, 8},
    {N_FIXED_TIMESPAN, UASSET_CORE_TIMESPAN, 8},
    {N_FIXED_FRAME_NUMBER, UASSET_CORE_FRAME_NUMBER, 4},
};
enum { FIXED_COUNT = sizeof(GFixed) / sizeof(GFixed[0]) };
static const uint8_t GFixedBytes[] = {0x08, 7,    6,    5,    4,    3,    2,    1,
                                      0xff, 0xfe, 0xfd, 0xfc, 0xfb, 0xfa, 0xf9, 0xf8};

static struct fixture make_core_fixture(enum scenario mode) {
    struct fixture f = {0};
    size_t at = 0;
    f.bytes[at++] = 0xfa;
    f.script_start = at;
    f.bytes[at++] = 0;
    tag(f.bytes, &at, N_EXTRA, N_OPAQUE, N_CORE, mode == UNKNOWN_NEIGHBOR_FLAG ? UNKNOWN_FLAGS : 0,
        GOpaque, sizeof(GOpaque), 0);
    for (size_t i = 0; i < FIXED_COUNT; ++i) {
        uint8_t flags = NATIVE | PROPERTY_GUID;
        size_t size = GFixed[i].size;
        uint32_t owner = N_CORE;
        if (i == 0) {
            if (mode == WRONG_NAMESPACE)
                owner = N_WRONG_OWNER;
            if (mode == TAGGED_INSTEAD_OF_NATIVE)
                flags = PROPERTY_GUID;
            if (mode == NATIVE_WRONG_WIDTH)
                --size;
            if (mode == SKIPPED_VALUE) {
                flags = SKIP;
                size = 0;
            }
        }
        f.field_offset[i] = tag(f.bytes, &at, N_FIRST_FIELD + (uint32_t)i, GFixed[i].name, owner,
                                flags, GFixedBytes, size, i == 0 && mode == CUSTOM_STRUCT_GUID);
    }
    name(f.bytes, &at, N_NONE);
    f.script_end = at;
    word(f.bytes, &at, 1, 4);
    memcpy(f.bytes + at, GGuid, sizeof(GGuid));
    at += sizeof(GGuid);
    f.bytes[at++] = 0xec;
    f.payload_size = at;
    return f;
}

static uasset_package* save_reopen(uasset_package* p) {
    uint8_t* bytes = NULL;
    size_t size = 0;
    uasset_error error;
    if (uasset_package_write_memory(p, NULL, &bytes, &size, &error) != UASSET_OK) {
        fprintf(stderr, "Write: %s\n", error.message);
        ++GFailures;
        return NULL;
    }
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    uasset_package* reopened = uasset_package_open_memory(bytes, size, &options, &error);
    uasset_buffer_release(bytes);
    if (!reopened) {
        fprintf(stderr, "Open: %s\n", error.message);
        ++GFailures;
    }
    return reopened;
}

static uasset_package* fixture_package(const struct fixture* f) {
    uasset_package* p = uasset_package_create(NULL);
    CHECK(p != NULL);
    if (!p)
        return NULL;
    uint32_t index = 0;
    for (uint32_t i = 0; i < N_COUNT; ++i)
        CHECK(uasset_package_add_name(p, GNames[i], &index, NULL) == UASSET_OK && index == i);
    uasset_import_info imp = {0};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(p, &imp, &index, NULL) == UASSET_OK && index == 0);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(p, &imp, &index, NULL) == UASSET_OK && index == 1);
    uasset_export_info exp = {0};
    exp.class_index = -2;
    exp.object_name.index = N_EXPORT;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = (int64_t)f->script_start;
    exp.script_serialization_end_offset = (int64_t)f->script_end;
    CHECK(uasset_package_add_export(p, &exp, f->bytes, f->payload_size, &index, NULL) == UASSET_OK &&
          index == 0);
    uasset_package* opened = save_reopen(p);
    uasset_package_release(p);
    return opened;
}

static void exact_export(uasset_package* p, const struct fixture* f) {
    const uint8_t* bytes = NULL;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(p, 0, &bytes, &size, NULL) == UASSET_OK && bytes != NULL &&
          size == f->payload_size && !memcmp(bytes, f->bytes, size));
}

static void roundtrip(void) {
    struct fixture f = make_fixture(WELL_FORMED);
    uasset_package* p = fixture_package(&f);
    if (!p)
        return;
    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* tags = NULL;
    CHECK(uasset_package_read_export_properties(p, 0, &frame, &tags, NULL) == UASSET_OK);
    CHECK(tags && uasset_tagged_property_list_count(tags) == KIND_COUNT + FIRST_NATIVE);
    CHECK(frame.stream.offset == f.script_start &&
          frame.stream.length == f.script_end - f.script_start && frame.has_lazy_guid &&
          frame.lazy_guid_words[3] == 4);
    uasset_tagged_property_list_release(tags);
    for (uint32_t i = 0; i < KIND_COUNT; ++i) {
        const struct kind* k = &GKinds[i];
        const uint64_t expected = k->width == UASSET_FLOAT_STRUCT_BINARY32
                                      ? UINT64_C(0x3f800000)
                                      : UINT64_C(0x3ff0000000000000);
        if (k->is_geometry) {
            uasset_native_geometry_value value = {0};
            CHECK(uasset_package_get_native_geometry_property(p, &frame.stream, i + FIRST_NATIVE,
                                                          &value, NULL) == UASSET_OK);
            CHECK(value.kind == k->stored_kind && value.component_width == k->width);
            if (k->is_box) {
                CHECK(value.value.box.min_bits[0] == expected &&
                      value.value.box.is_valid_byte == BOX_IS_VALID);
            } else
                CHECK(value.value.matrix_row_major[0] == expected);
        } else {
            uasset_float_struct_value value = {0};
            CHECK(uasset_package_get_native_float_struct_property(p, &frame.stream, i + FIRST_NATIVE,
                                                              &value, NULL) == UASSET_OK);
            CHECK(value.kind == k->stored_kind && value.component_width == k->width &&
                  value.component_bits[0] == expected);
        }
    }

    uasset_float_struct_value vector = {0};
    CHECK(uasset_package_get_native_float_struct_property(p, &frame.stream, FIRST_NATIVE, &vector,
                                                      NULL) == UASSET_OK);
    vector.component_width = UASSET_FLOAT_STRUCT_BINARY32;
    CHECK(uasset_package_set_native_float_struct_property(p, &frame.stream, FIRST_NATIVE, &vector,
                                                      NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_native_float_struct_property(p, &frame.stream, BOX_ORDINAL, &vector,
                                                      NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    exact_export(p, &f);
    vector.component_width = UASSET_FLOAT_STRUCT_BINARY64;
    vector.component_bits[2] = UINT64_C(0xc000000000000000);
    CHECK(uasset_package_set_native_float_struct_property(p, &frame.stream, FIRST_NATIVE, &vector,
                                                      NULL) == UASSET_OK);
    f.bytes[f.field_offset[0] + 23] = 0xc0; /* -2.0, final byte of the third double. */
    uasset_native_geometry_value box = {0};
    CHECK(uasset_package_get_native_geometry_property(p, &frame.stream, BOX_ORDINAL, &box, NULL) ==
          UASSET_OK);
    box.value.box.is_valid_byte = 0x71;
    CHECK(uasset_package_set_native_geometry_property(p, &frame.stream, BOX_ORDINAL, &box, NULL) ==
          UASSET_OK);
    f.bytes[f.field_offset[KIND_COUNT - 2] + GKinds[KIND_COUNT - 2].bytes - 1] = 0x71;

    uasset_package* reopened = save_reopen(p);
    uasset_package_release(p);
    if (!reopened)
        return;
    exact_export(reopened, &f);
    CHECK(uasset_package_get_native_float_struct_property(reopened, &frame.stream, FIRST_NATIVE,
                                                      &vector, NULL) == UASSET_OK &&
          vector.component_bits[2] == UINT64_C(0xc000000000000000));
    CHECK(uasset_package_get_native_geometry_property(reopened, &frame.stream, BOX_ORDINAL, &box,
                                                  NULL) == UASSET_OK &&
          box.value.box.is_valid_byte == 0x71);
    uasset_package_release(reopened);
}

static void refused(enum scenario mode, uasset_status expected) {
    const struct fixture f = make_fixture(mode);
    uasset_package* p = fixture_package(&f);
    if (!p)
        return;
    const uasset_tagged_stream_range range = {f.script_start, f.script_end - f.script_start, 0, 1};
    uasset_float_struct_value out;
    unsigned char before[sizeof(out)];
    const uasset_float_struct_value replacement = {
        UASSET_FLOAT_STRUCT_VECTOR, UASSET_FLOAT_STRUCT_BINARY64, {0}};
    memset(&out, 0xa1, sizeof(out));
    memcpy(before, &out, sizeof(out));
    CHECK(uasset_package_get_native_float_struct_property(p, &range, FIRST_NATIVE, &out, NULL) ==
          expected);
    CHECK(!memcmp(before, &out, sizeof(out)));
    CHECK(uasset_package_set_native_float_struct_property(p, &range, FIRST_NATIVE, &replacement,
                                                      NULL) == expected);
    exact_export(p, &f);
    uasset_package_release(p);
}

static void core_roundtrip(void) {
    struct fixture f = make_core_fixture(WELL_FORMED);
    uasset_package* p = fixture_package(&f);
    if (!p)
        return;
    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* tags = NULL;
    CHECK(uasset_package_read_export_properties(p, 0, &frame, &tags, NULL) == UASSET_OK);
    CHECK(tags && uasset_tagged_property_list_count(tags) == FIXED_COUNT + FIRST_NATIVE);
    CHECK(frame.stream.offset == f.script_start &&
          frame.stream.length == f.script_end - f.script_start && frame.has_lazy_guid);
    uasset_tagged_property_list_release(tags);

    for (uint32_t i = 0; i < FIXED_COUNT; ++i) {
        uasset_core_struct_value v = {0};
        const uint32_t ordinal = i + FIRST_NATIVE;
        CHECK(uasset_package_get_native_core_struct_property(p, &frame.stream, ordinal, &v, NULL) ==
                  UASSET_OK &&
              v.kind == GFixed[i].kind);
        size_t changed = f.field_offset[i];
        switch (v.kind) {
        case UASSET_CORE_GUID:
            CHECK(v.value.guid_words[0] == UINT32_C(0x05060708) &&
                  v.value.guid_words[1] == UINT32_C(0x01020304) &&
                  v.value.guid_words[2] == UINT32_C(0xfcfdfeff) &&
                  v.value.guid_words[3] == UINT32_C(0xf8f9fafb));
            v.value.guid_words[3] = UINT32_C(0xf8f9fadb);
            changed += 12;
            break;
        case UASSET_CORE_COLOR:
            CHECK(v.value.packed_color == UINT32_C(0x05060708));
            v.value.packed_color = UINT32_C(0x050607db);
            break;
        case UASSET_CORE_DATETIME:
        case UASSET_CORE_TIMESPAN: {
            CHECK(v.value.ticks == INT64_C(0x0102030405060708));
            uasset_core_struct_value wrong = v;
            wrong.kind = v.kind == UASSET_CORE_DATETIME ? UASSET_CORE_TIMESPAN : UASSET_CORE_DATETIME;
            CHECK(uasset_package_set_native_core_struct_property(p, &frame.stream, ordinal, &wrong,
                                                             NULL) == UASSET_ERROR_INVALID_ARGUMENT);
            exact_export(p, &f);
            v.value.ticks = INT64_C(0x01020304050607db);
            break;
        }
        case UASSET_CORE_FRAME_NUMBER:
            CHECK(v.value.frame_number == INT32_C(0x05060708));
            v.value.frame_number = INT32_C(0x050607db);
            break;
        default:
            CHECK(0);
            break;
        }
        CHECK(uasset_package_set_native_core_struct_property(p, &frame.stream, ordinal, &v, NULL) ==
              UASSET_OK);
        f.bytes[changed] = 0xdb;
        exact_export(p, &f);
    }
    uasset_package* reopened = save_reopen(p);
    uasset_package_release(p);
    if (!reopened)
        return;
    exact_export(reopened, &f);
    uasset_core_struct_value check = {0};
    CHECK(uasset_package_get_native_core_struct_property(reopened, &frame.stream, FIRST_NATIVE, &check,
                                                     NULL) == UASSET_OK &&
          check.kind == UASSET_CORE_GUID && check.value.guid_words[3] == UINT32_C(0xf8f9fadb));
    uasset_package_release(reopened);
}

static void core_refused(enum scenario mode, uasset_status expected) {
    const struct fixture f = make_core_fixture(mode);
    uasset_package* p = fixture_package(&f);
    if (!p)
        return;
    const uasset_tagged_stream_range range = {f.script_start, f.script_end - f.script_start, 0, 1};
    uasset_core_struct_value out;
    unsigned char before[sizeof(out)];
    uasset_core_struct_value replace = {0};
    replace.kind = UASSET_CORE_GUID;
    memset(&out, 0x2c, sizeof(out));
    memcpy(before, &out, sizeof(out));
    CHECK(uasset_package_get_native_core_struct_property(p, &range, FIRST_NATIVE, &out, NULL) ==
          expected);
    CHECK(!memcmp(before, &out, sizeof(out)));
    CHECK(uasset_package_set_native_core_struct_property(p, &range, FIRST_NATIVE, &replace, NULL) ==
          expected);
    exact_export(p, &f);
    uasset_package_release(p);
}

int main(void) {
    roundtrip();
    refused(WRONG_NAMESPACE, UASSET_ERROR_UNSUPPORTED_OPERATION);
    refused(CUSTOM_STRUCT_GUID, UASSET_ERROR_UNSUPPORTED_OPERATION);
    refused(TAGGED_INSTEAD_OF_NATIVE, UASSET_ERROR_UNSUPPORTED_OPERATION);
    refused(NATIVE_WRONG_WIDTH, UASSET_ERROR_MALFORMED_PROPERTY);
    refused(SKIPPED_VALUE, UASSET_ERROR_UNSUPPORTED_OPERATION);
    refused(UNKNOWN_NEIGHBOR_FLAG, UASSET_ERROR_UNSUPPORTED_OPERATION);
    core_roundtrip();
    core_refused(WRONG_NAMESPACE, UASSET_ERROR_UNSUPPORTED_OPERATION);
    core_refused(CUSTOM_STRUCT_GUID, UASSET_ERROR_UNSUPPORTED_OPERATION);
    core_refused(TAGGED_INSTEAD_OF_NATIVE, UASSET_ERROR_UNSUPPORTED_OPERATION);
    core_refused(NATIVE_WRONG_WIDTH, UASSET_ERROR_MALFORMED_PROPERTY);
    core_refused(SKIPPED_VALUE, UASSET_ERROR_UNSUPPORTED_OPERATION);
    core_refused(UNKNOWN_NEIGHBOR_FLAG, UASSET_ERROR_UNSUPPORTED_OPERATION);
    return GFailures ? 1 : 0;
}
