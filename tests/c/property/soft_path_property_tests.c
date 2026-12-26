#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/soft_path.h>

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
    N_FIRST,
    N_SOFT_PROPERTY,
    N_SECOND,
    N_STRUCT_PROPERTY,
    N_TARGET_PACKAGE,
    N_TARGET_ASSET,
    N_SOFT_PATH,
    N_ALIAS_PROPERTY,
    N_ASSET_OBJECT_PROPERTY,
    N_COUNT,
    SUPPORTS_UTF8 = 192,
    PRESERVES_NUL = 193,
    NATIVE = 0x08,
    PREFIX = 0xa1,
    TAIL = 0xbd
};
static const char* const GNames[N_COUNT] = {"None",
                                            "/Script/CoreUObject",
                                            "Package",
                                            "Class",
                                            "Object",
                                            "SyntheticSoftRef",
                                            "PlainSoftRef",
                                            "SoftObjectProperty",
                                            "NativeSoftRef",
                                            "StructProperty",
                                            "/Game/Example/Asset",
                                            "Asset",
                                            "SoftObjectPath",
                                            "AliasSoftRef",
                                            "AssetObjectProperty"};
static const uasset_custom_version_key GFortniteMain = {0x601d1886U, 0xac644f84U, 0xaa16d3deU,
                                                    0x0deac7d6U};

/** Manual §08.6 and §01.4.2 layout. The int32 prefix counts the UTF-8 bytes,
 * not characters, and there is no implicit terminal NUL on the wire. */
static const uint8_t GInlinePart[] = {10, 0, 0, 0, 0, 0, 0, 0, 11,  0,   0,   0,
                                      2,  0, 0, 0, 4, 0, 0, 0, 'P', 'a', 'r', 't'};
static const uint8_t GInlineWithNul[] = {10, 0, 0, 0, 0, 0, 0, 0, 11,   0,    0, 0,
                                         0,  0, 0, 0, 3, 0, 0, 0, 0xc3, 0xa9, 0};
static const uint8_t GNull[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static const uint8_t GMultibyte[] = {0xc3, 0xa9, 0};

static void le32(uint8_t* out, size_t* offset, uint32_t word) {
    for (unsigned int i = 0; i < 4; ++i)
        out[(*offset)++] = (uint8_t)(word >> (i * 8U));
}

static void name(uint8_t* out, size_t* offset, uint32_t index) {
    le32(out, offset, index);
    le32(out, offset, 0);
}

static void node(uint8_t* out, size_t* offset, uint32_t index, uint32_t children) {
    name(out, offset, index);
    le32(out, offset, children);
}

static uasset_package* package_with_names(int32_t version) {
    uasset_package* p = uasset_package_create(NULL);
    CHECK(p != NULL);
    if (!p)
        return NULL;
    if (version >= 0)
        CHECK(uasset_package_declare_custom_version(p, GFortniteMain, version, NULL) == UASSET_OK);
    for (uint32_t i = 0; i < N_COUNT; ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(uasset_package_add_name(p, GNames[i], &index, NULL) == UASSET_OK && index == i);
    }
    return p;
}

static void direct_golden(void) {
    uasset_package* p = package_with_names(PRESERVES_NUL);
    if (!p)
        return;
    uasset_soft_path_value out = {0};
    CHECK(uasset_package_decode_soft_path_value(p, GInlinePart, sizeof(GInlinePart), &out, NULL) ==
          UASSET_OK);
    CHECK(out.table_index == -1 && out.package_name.index == N_TARGET_PACKAGE &&
          out.package_name.number == 0 && out.asset_name.index == N_TARGET_ASSET &&
          out.asset_name.number == 2 && out.sub_path.length == 4 && out.sub_path.data &&
          !memcmp(out.sub_path.data, "Part", 4) && out.sub_path.data[4] == 0);
    uasset_string_release(&out.sub_path);
    CHECK(uasset_package_decode_soft_path_value(p, GInlineWithNul, sizeof(GInlineWithNul), &out,
                                            NULL) == UASSET_OK);
    CHECK(out.sub_path.length == sizeof(GMultibyte) && out.sub_path.data &&
          !memcmp(out.sub_path.data, GMultibyte, sizeof(GMultibyte)) &&
          out.sub_path.data[sizeof(GMultibyte)] == 0);
    uasset_string_release(&out.sub_path);
    CHECK(uasset_package_decode_soft_path_value(p, GNull, sizeof(GNull), &out, NULL) == UASSET_OK &&
          out.table_index == -1 && out.package_name.index == N_NONE &&
          out.asset_name.index == N_NONE && out.sub_path.length == 0);
    uasset_string_release(&out.sub_path);
    uasset_package_release(p);
}

static void rejects_malformed(void) {
    uasset_package* p = package_with_names(PRESERVES_NUL);
    if (!p)
        return;
    uasset_soft_path_value result;
    unsigned char before[sizeof(result)];
    memset(&result, 0xa5, sizeof(result));
    memcpy(before, &result, sizeof(result));
    for (size_t size = 0; size < sizeof(GInlinePart); ++size) {
        CHECK(uasset_package_decode_soft_path_value(p, GInlinePart, size, &result, NULL) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(!memcmp(before, &result, sizeof(result)));
    }
    uint8_t modified[sizeof(GInlinePart) + 1];
    memcpy(modified, GInlinePart, sizeof(GInlinePart));
    modified[sizeof(GInlinePart)] = 0;
    CHECK(uasset_package_decode_soft_path_value(p, modified, sizeof(modified), &result, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY); /* extraneous wire terminator */
    modified[sizeof(GInlinePart) - 1] = 0xff;
    CHECK(uasset_package_decode_soft_path_value(p, modified, sizeof(GInlinePart), &result, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY); /* invalid UTF-8 */
    memcpy(modified, GInlinePart, sizeof(GInlinePart));
    modified[0] = UINT8_MAX;
    CHECK(uasset_package_decode_soft_path_value(p, modified, sizeof(GInlinePart), &result, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY); /* out of range name */
    memcpy(modified, GInlinePart, sizeof(GInlinePart));
    memset(modified + 16, 0xff, 4);
    CHECK(uasset_package_decode_soft_path_value(p, modified, sizeof(GInlinePart), &result, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY); /* negative byte count */
    CHECK(!memcmp(before, &result, sizeof(result)));
    uasset_package_release(p);

    const int32_t unsupported[] = {-1, SUPPORTS_UTF8};
    for (size_t i = 0; i < sizeof(unsupported) / sizeof(unsupported[0]); ++i) {
        p = package_with_names(unsupported[i]);
        if (p) {
            CHECK(uasset_package_decode_soft_path_value(p, GInlinePart, sizeof(GInlinePart), &result,
                                                    NULL) == UASSET_ERROR_UNSUPPORTED_VERSION);
            CHECK(!memcmp(before, &result, sizeof(result)));
            uasset_package_release(p);
        }
    }
}

static void tagged_export(void) {
    uasset_package* p = package_with_names(PRESERVES_NUL);
    if (!p)
        return;
    enum { PAYLOAD_CAPACITY = 256 };
    uint8_t wire[PAYLOAD_CAPACITY] = {0};
    size_t at = 0;
    wire[at++] = PREFIX;
    const size_t script_start = at;
    wire[at++] = 0; /* class control */
    name(wire, &at, N_FIRST);
    node(wire, &at, N_SOFT_PROPERTY, 0);
    le32(wire, &at, sizeof(GInlinePart));
    wire[at++] = 0;
    const size_t plain_value = at;
    memcpy(wire + at, GInlinePart, sizeof(GInlinePart));
    at += sizeof(GInlinePart);
    name(wire, &at, N_SECOND);
    node(wire, &at, N_STRUCT_PROPERTY, 1);
    node(wire, &at, N_SOFT_PATH, 1);
    node(wire, &at, N_CORE, 0);
    le32(wire, &at, sizeof(GInlineWithNul));
    wire[at++] = NATIVE;
    memcpy(wire + at, GInlineWithNul, sizeof(GInlineWithNul));
    at += sizeof(GInlineWithNul);
    name(wire, &at, N_ALIAS_PROPERTY);
    node(wire, &at, N_ASSET_OBJECT_PROPERTY, 0);
    le32(wire, &at, sizeof(GInlinePart));
    wire[at++] = 0;
    memcpy(wire + at, GInlinePart, sizeof(GInlinePart));
    at += sizeof(GInlinePart);
    name(wire, &at, N_NONE);
    const size_t script_end = at;
    le32(wire, &at, 0); /* no lazy GUID outside the script frame */
    wire[at++] = TAIL;

    uasset_import_info imp = {0};
    uint32_t index = 0;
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
    exp.script_serialization_start_offset = (int64_t)script_start;
    exp.script_serialization_end_offset = (int64_t)script_end;
    CHECK(uasset_package_add_export(p, &exp, wire, at, &index, NULL) == UASSET_OK && index == 0);
    uint8_t* bytes = NULL;
    size_t size = 0;
    CHECK(uasset_package_write_memory(p, NULL, &bytes, &size, NULL) == UASSET_OK);
    uasset_package_release(p);
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    p = uasset_package_open_memory(bytes, size, &options, NULL);
    uasset_buffer_release(bytes);
    CHECK(p != NULL);
    if (!p)
        return;

    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_export_properties(p, 0, &frame, &list, NULL) == UASSET_OK &&
          uasset_tagged_property_list_count(list) == 3);
    uasset_tagged_property_list_release(list);
    uasset_soft_path_value out = {0};
    CHECK(uasset_package_get_soft_path_property(p, &frame.stream, 0, &out, NULL) == UASSET_OK &&
          out.asset_name.number == 2 && out.table_index == -1 && out.sub_path.length == 4 &&
          out.sub_path.data && !memcmp(out.sub_path.data, "Part", 4));
    uasset_string_release(&out.sub_path);
    CHECK(uasset_package_get_soft_path_property(p, &frame.stream, 1, &out, NULL) == UASSET_OK &&
          out.asset_name.number == 0 && out.table_index == -1 &&
          out.sub_path.length == sizeof(GMultibyte) && out.sub_path.data &&
          !memcmp(out.sub_path.data, GMultibyte, sizeof(GMultibyte)));
    uasset_string_release(&out.sub_path);
    CHECK(uasset_package_get_soft_path_property(p, &frame.stream, 2, &out, NULL) == UASSET_OK &&
          out.asset_name.number == 2 && out.table_index == -1 && out.sub_path.length == 4 &&
          out.sub_path.data && !memcmp(out.sub_path.data, "Part", 4));
    uasset_string_release(&out.sub_path);
    const uint8_t* actual = NULL;
    size_t actual_size = 0;
    CHECK(uasset_package_get_export_payload(p, 0, &actual, &actual_size, NULL) == UASSET_OK && actual &&
          actual_size == at && !memcmp(actual, wire, at));
    const uint8_t edited[4] = {0xc2, 0xa3, 0, 'b'};  /* UTF-8 pound sign, NUL, b. */
    const uint8_t invalid[4] = {0xc0, 0xaf, 0, 'b'}; /* Invalid overlong encoding. */
    const uasset_name_ref target = {N_TARGET_ASSET, 7};
    CHECK(uasset_package_set_soft_path_property_index(p, &frame.stream, 0, 0, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_soft_path_property_inline(p, &frame.stream, 1, target, edited,
                                                   sizeof(edited), NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION); /* Native sibling stays untouched. */
    CHECK(uasset_package_set_soft_path_property_inline(p, &frame.stream, 2, target, edited,
                                                   sizeof(edited), NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION); /* Historical alias is read-only. */
    CHECK(uasset_package_set_soft_path_property_inline(p, &frame.stream, 0, target, invalid,
                                                   sizeof(invalid),
                                                   NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_soft_path_property_inline(p, &frame.stream, 0, target, edited,
                                                   sizeof(edited) - 1,
                                                   NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_soft_path_property_inline(p, &frame.stream, 0, (uasset_name_ref){N_NONE, 0},
                                                   edited, sizeof(edited),
                                                   NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_soft_path_property_inline(p, &frame.stream, 0, (uasset_name_ref){N_COUNT, 1},
                                                   edited, sizeof(edited),
                                                   NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_soft_path_property_inline(
              p, &frame.stream, 0, (uasset_name_ref){N_TARGET_ASSET, -1}, edited, sizeof(edited),
              NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_export_payload(p, 0, &actual, &actual_size, NULL) == UASSET_OK && actual &&
          actual_size == at && !memcmp(actual, wire, at));
    CHECK(uasset_package_set_soft_path_property_inline(p, &frame.stream, 0, target, edited,
                                                   sizeof(edited), NULL) == UASSET_OK);
    wire[plain_value + 12] = 7;
    memcpy(wire + plain_value + 20, edited, sizeof(edited));
    bytes = NULL;
    size = 0;
    CHECK(uasset_package_write_memory(p, NULL, &bytes, &size, NULL) == UASSET_OK);
    uasset_package_release(p);
    p = uasset_package_open_memory(bytes, size, &options, NULL);
    uasset_buffer_release(bytes);
    CHECK(p != NULL);
    if (!p)
        return;
    CHECK(uasset_package_get_soft_path_property(p, &frame.stream, 0, &out, NULL) == UASSET_OK &&
          out.asset_name.number == 7 && out.package_name.index == N_TARGET_PACKAGE &&
          out.package_name.number == 0 && out.table_index == -1 &&
          out.sub_path.length == sizeof(edited) && out.sub_path.data &&
          !memcmp(out.sub_path.data, edited, sizeof(edited)));
    uasset_string_release(&out.sub_path);
    CHECK(uasset_package_get_export_payload(p, 0, &actual, &actual_size, NULL) == UASSET_OK && actual &&
          actual_size == at && !memcmp(actual, wire, at));
    uasset_package_release(p);
}

int main(void) {
    direct_golden();
    rejects_malformed();
    tagged_export();
    return GFailures ? 1 : 0;
}
