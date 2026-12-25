#include <libuasset/advanced/package/top_level_path.h>
#include <libuasset/advanced/property/object_properties.h>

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
    N_TARGET,
    N_STRUCT_PROPERTY,
    N_TOP_LEVEL_PATH,
    N_NAME_PROPERTY,
    N_PACKAGE_NAME,
    N_ASSET_NAME,
    N_ACTUAL_PACKAGE,
    N_ACTUAL_ASSET,
    N_FUTURE,
    N_OTHER_PACKAGE,
    N_SOFT_PATH,
    N_COUNT
};
static const char* const GNames[N_COUNT] = {"None",
                                            "/Script/CoreUObject",
                                            "Package",
                                            "Class",
                                            "Object",
                                            "PathFixture",
                                            "Target",
                                            "StructProperty",
                                            "TopLevelAssetPath",
                                            "NameProperty",
                                            "PackageName",
                                            "AssetName",
                                            "/Game/Synthetic",
                                            "Synthetic",
                                            "Future",
                                            "/Script/Unknown",
                                            "SoftObjectPath"};
enum {
    HAS_ARRAY_INDEX = 0x01,
    HAS_PROPERTY_GUID = 0x02,
    NATIVE = 0x08,
    SKIPPED = 0x20,
    UNKNOWN = 0x80
};
enum Scenario {
    BOTH,
    OMIT_PACKAGE,
    SKIP_ASSET,
    EXPLICIT_NONE,
    DUPLICATE_PACKAGE,
    ARRAY_ASSET,
    WRONG_MEMBER,
    BAD_NAME,
    BAD_SUFFIX,
    SHORT_NAME,
    UNKNOWN_FIELD_FLAG,
    EXTRA_AFTER_NONE,
    MISSING_NONE,
    WRONG_OWNER,
    WRONG_OUTER_TYPE,
    NATIVE_OUTER
};

struct Fixture {
    uint8_t bytes[256];
    size_t begin;
    size_t end;
    size_t size;
};

static const uint8_t GGuid[] = {0x19, 0x02, 0x03, 0x04, 0x05, 0xff, 0x07, 0x08,
                                0x09, 0x10, 0x11, 0x12, 0xdd, 0x14, 0x15, 0x16};

/** Independently encode primitive fields and known tagged boundaries. */
static void le32(uint8_t* out, size_t* cursor, uint32_t value) {
    for (unsigned int i = 0; i < 4; ++i)
        out[(*cursor)++] = (uint8_t)(value >> (8U * i));
}
static void name(uint8_t* out, size_t* cursor, uint32_t index) {
    le32(out, cursor, index);
    le32(out, cursor, 0);
}
static void node(uint8_t* out, size_t* cursor, uint32_t index, uint32_t children) {
    name(out, cursor, index);
    le32(out, cursor, children);
}
static void member(uint8_t* buffer, size_t* cursor, uint32_t key, uint32_t type, uint32_t index,
                   uint32_t number, size_t size, uint8_t flags) {
    name(buffer, cursor, key);
    node(buffer, cursor, type, 0);
    le32(buffer, cursor, (uint32_t)size);
    buffer[(*cursor)++] = flags;
    if (flags & HAS_ARRAY_INDEX)
        le32(buffer, cursor, 1);
    uint8_t value[8];
    size_t at = 0;
    le32(value, &at, index);
    le32(value, &at, number);
    memcpy(buffer + *cursor, value, size);
    *cursor += size;
}

static struct Fixture fixture(enum Scenario mode) {
    struct Fixture f = {0};
    size_t cursor = 0;
    f.bytes[cursor++] = 0xbb; /* opaque export prefix */
    f.begin = cursor;
    f.bytes[cursor++] = 0; /* class control */

    uint8_t nested[144];
    size_t length = 0;
    const uint8_t asset_flags = mode == SKIP_ASSET    ? SKIPPED
                                : mode == ARRAY_ASSET ? HAS_ARRAY_INDEX
                                                      : 0;
    member(nested, &length, N_ASSET_NAME, mode == WRONG_MEMBER ? N_FUTURE : N_NAME_PROPERTY,
           N_ACTUAL_ASSET, mode == BAD_SUFFIX ? UINT32_MAX : 7,
           mode == SKIP_ASSET   ? 0
           : mode == SHORT_NAME ? 7
                                : 8,
           asset_flags);
    member(nested, &length, N_FUTURE, N_FUTURE, 0x42, 0, 1,
           mode == UNKNOWN_FIELD_FLAG ? UNKNOWN : 0);
    if (mode != OMIT_PACKAGE)
        member(nested, &length, N_PACKAGE_NAME, N_NAME_PROPERTY,
               mode == BAD_NAME        ? UINT32_MAX
               : mode == EXPLICIT_NONE ? N_NONE
                                       : N_ACTUAL_PACKAGE,
               0, 8, 0);
    if (mode == DUPLICATE_PACKAGE)
        member(nested, &length, N_PACKAGE_NAME, N_NAME_PROPERTY, 0, 0, 0, SKIPPED);
    if (mode != MISSING_NONE)
        name(nested, &length, N_NONE);
    if (mode == EXTRA_AFTER_NONE)
        nested[length++] = 0x89;

    name(f.bytes, &cursor, N_TARGET);
    node(f.bytes, &cursor, N_STRUCT_PROPERTY, 1);
    node(f.bytes, &cursor, mode == WRONG_OUTER_TYPE ? N_SOFT_PATH : N_TOP_LEVEL_PATH, 1);
    node(f.bytes, &cursor, mode == WRONG_OWNER ? N_OTHER_PACKAGE : N_CORE, 0);
    le32(f.bytes, &cursor, (uint32_t)length);
    f.bytes[cursor++] = HAS_PROPERTY_GUID | (mode == NATIVE_OUTER ? NATIVE : 0);
    memcpy(f.bytes + cursor, GGuid, sizeof(GGuid));
    cursor += sizeof(GGuid);
    memcpy(f.bytes + cursor, nested, length);
    cursor += length;
    name(f.bytes, &cursor, N_NONE);
    f.end = cursor;
    le32(f.bytes, &cursor, 0); /* absent lazy GUID */
    f.bytes[cursor++] = 0xa4;  /* opaque export suffix */
    f.size = cursor;
    return f;
}

static lu_package* reopen(const struct Fixture* f) {
    lu_package* p = lu_package_create(NULL);
    CHECK(p != NULL);
    if (!p)
        return NULL;
    uint32_t index = 0;
    for (uint32_t i = 0; i < N_COUNT; ++i)
        CHECK(lu_package_add_name(p, GNames[i], &index, NULL) == LU_OK && index == i);
    lu_import_info imp = {0};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(lu_package_add_import(p, &imp, &index, NULL) == LU_OK && index == 0);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(lu_package_add_import(p, &imp, &index, NULL) == LU_OK && index == 1);

    lu_export_info exp = {0};
    exp.class_index = -2;
    exp.object_name.index = N_EXPORT;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = (int64_t)f->begin;
    exp.script_serialization_end_offset = (int64_t)f->end;
    CHECK(lu_package_add_export(p, &exp, f->bytes, f->size, &index, NULL) == LU_OK && index == 0);
    uint8_t* wire = NULL;
    size_t size = 0;
    lu_error error;
    if (lu_package_write_memory(p, NULL, &wire, &size, &error) != LU_OK) {
        fprintf(stderr, "Save: %s\n", error.message);
        ++GFailures;
        lu_package_release(p);
        return NULL;
    }
    lu_package_release(p);
    lu_open_options options;
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    p = lu_package_open_memory(wire, size, &options, &error);
    lu_buffer_release(wire);
    if (!p) {
        fprintf(stderr, "Open: %s\n", error.message);
        ++GFailures;
    }
    return p;
}

static void check(enum Scenario mode, lu_status expected, uint32_t presence) {
    const struct Fixture f = fixture(mode);
    lu_package* p = reopen(&f);
    if (!p)
        return;
    lu_object_property_frame frame = {0};
    lu_tagged_property_list* properties = NULL;
    CHECK(lu_package_read_export_properties(p, 0, &frame, &properties, NULL) == LU_OK &&
          properties && lu_tagged_property_list_count(properties) == 1 &&
          frame.stream.offset == f.begin && frame.stream.length == f.end - f.begin);
    lu_tagged_property_list_release(properties);

    lu_top_level_path_value path;
    unsigned char before[sizeof(path)];
    memset(&path, 0xcd, sizeof(path));
    memcpy(before, &path, sizeof(path));
    CHECK(lu_package_get_top_level_asset_path_property(p, &frame.stream, 0, &path, NULL) ==
          expected);
    if (expected == LU_OK) {
        CHECK(path.present == presence);
        CHECK(path.package_name.index ==
              ((presence & LU_TOP_LEVEL_PATH_PACKAGE_NAME) && mode != EXPLICIT_NONE
                   ? N_ACTUAL_PACKAGE
                   : N_NONE));
        CHECK(path.package_name.number == 0);
        CHECK(path.asset_name.index ==
              ((presence & LU_TOP_LEVEL_PATH_ASSET_NAME) ? N_ACTUAL_ASSET : N_NONE));
        CHECK(path.asset_name.number == ((presence & LU_TOP_LEVEL_PATH_ASSET_NAME) ? 7 : 0));
    } else
        CHECK(!memcmp(before, &path, sizeof(path)));

    CHECK(lu_package_get_top_level_asset_path_property(p, &frame.stream, 1, &path, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    const uint8_t* actual = NULL;
    size_t size = 0;
    CHECK(lu_package_get_export_payload(p, 0, &actual, &size, NULL) == LU_OK && actual != NULL &&
          size == f.size && !memcmp(actual, f.bytes, size));
    lu_package_release(p);
}

int main(void) {
    const uint32_t both = LU_TOP_LEVEL_PATH_PACKAGE_NAME | LU_TOP_LEVEL_PATH_ASSET_NAME;
    check(BOTH, LU_OK, both);
    check(OMIT_PACKAGE, LU_OK, LU_TOP_LEVEL_PATH_ASSET_NAME);
    check(SKIP_ASSET, LU_OK, LU_TOP_LEVEL_PATH_PACKAGE_NAME);
    check(EXPLICIT_NONE, LU_OK, both);
    check(DUPLICATE_PACKAGE, LU_ERROR_MALFORMED_PROPERTY, 0);
    check(ARRAY_ASSET, LU_ERROR_MALFORMED_PROPERTY, 0);
    check(WRONG_MEMBER, LU_ERROR_UNSUPPORTED_OPERATION, 0);
    check(BAD_NAME, LU_ERROR_MALFORMED_PROPERTY, 0);
    check(BAD_SUFFIX, LU_ERROR_MALFORMED_PROPERTY, 0);
    check(SHORT_NAME, LU_ERROR_MALFORMED_PROPERTY, 0);
    check(UNKNOWN_FIELD_FLAG, LU_ERROR_UNSUPPORTED_OPERATION, 0);
    check(EXTRA_AFTER_NONE, LU_ERROR_MALFORMED_PROPERTY, 0);
    check(MISSING_NONE, LU_ERROR_MALFORMED_PROPERTY, 0);
    check(WRONG_OWNER, LU_ERROR_UNSUPPORTED_OPERATION, 0);
    check(WRONG_OUTER_TYPE, LU_ERROR_UNSUPPORTED_OPERATION, 0);
    check(NATIVE_OUTER, LU_ERROR_UNSUPPORTED_OPERATION, 0);
    return GFailures ? 1 : 0;
}
