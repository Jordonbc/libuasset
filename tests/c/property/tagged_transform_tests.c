// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/transform.h>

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
    N_TRANSFORM,
    N_TRANSFORM3F,
    N_QUAT,
    N_QUAT4F,
    N_VECTOR,
    N_VECTOR3F,
    N_PROPERTY,
    N_ROTATION,
    N_TRANSLATION,
    N_SCALE,
    N_EXTRA,
    N_OPAQUE,
    N_NOT_CORE,
    N_COUNT
};
static const char* const GNames[N_COUNT] = {"None",           "/Script/CoreUObject",
                                            "Package",        "Class",
                                            "Object",         "SyntheticTransform",
                                            "StructProperty", "Transform",
                                            "Transform3f",    "Quat",
                                            "Quat4f",         "Vector",
                                            "Vector3f",       "WorldTransform",
                                            "Rotation",       "Translation",
                                            "Scale3D",        "Extra",
                                            "OpaqueProperty", "/Script/OtherPackage"};

enum {
    HAS_GUID = 0x02,
    NATIVE = 0x08,
    SKIP = 0x20,
    UNKNOWN_FLAG = 0x80,
    ROTATION64 = 32,
    VECTOR64 = 24,
    ROTATION32 = 16,
    VECTOR32 = 12,
    PAYLOAD_LIMIT = 512,
    PREFIX = 0xaa,
    SUFFIX = 0xdd
};

/** Hand-authored stock native values, intentionally different per field. */
static const uint8_t GRotation64[ROTATION64] = {0, 0, 0, 0,    0,    0, 0, 0x80, 0,    0,   0,
                                                0, 0, 0, 0xe0, 0x3f, 0, 0, 0,    0,    0,   0,
                                                0, 0, 0, 0,    0,    0, 0, 0,    0xf0, 0x3f};
static const uint8_t GTranslation64[VECTOR64] = {0, 0, 0,    0,    0, 0, 0, 0x40, 0, 0, 0, 0,
                                                 0, 0, 0x08, 0xc0, 0, 0, 0, 0,    0, 0, 0, 0};
static const uint8_t GScale64[VECTOR64] = {0, 0, 0, 0,    0, 0, 0xf0, 0x3f, 0, 0, 0,    0,
                                           0, 0, 0, 0x40, 0, 0, 0,    0,    0, 0, 0x08, 0x40};
static const uint8_t GRotation32[ROTATION32] = {0, 0, 0, 0x80, 0, 0, 0,    0x3f,
                                                0, 0, 0, 0,    0, 0, 0x80, 0x3f};
static const uint8_t GTranslation32[VECTOR32] = {0, 0, 0, 0x40, 0, 0, 0x40, 0xc0, 0, 0, 0, 0};
static const uint8_t GScale32[VECTOR32] = {0, 0, 0x80, 0x3f, 0, 0, 0, 0x40, 0, 0, 0x40, 0x40};
static const uint8_t GOpaque[] = {0xe1, 0xe2, 0xe3};
static const uint8_t GPropertyGuid[] = {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0};
static const uint8_t GNewX[] = {0, 0, 0, 0, 0, 0, 0x10, 0xc0};

/** Little-endian int32 written manually, independent of reader/writer helpers. */
static void put_word(uint8_t* p, size_t* at, uint32_t word) {
    for (unsigned int i = 0; i < 4; ++i)
        p[(*at)++] = (uint8_t)(word >> (8 * i));
}

static void put_name(uint8_t* p, size_t* at, uint32_t name) {
    put_word(p, at, name);
    put_word(p, at, 0);
}

static void put_node(uint8_t* p, size_t* at, uint32_t name, uint32_t children) {
    put_name(p, at, name);
    put_word(p, at, children);
}

/** Add one modern tag and return the byte offset of its serialized value. */
static size_t put_tag(uint8_t* p, size_t* at, uint32_t name, uint32_t type, uint32_t owner,
                      uint8_t flags, const uint8_t* value, uint32_t size) {
    put_name(p, at, name);
    if (type == N_OPAQUE)
        put_node(p, at, N_OPAQUE, 0);
    else {
        put_node(p, at, N_STRUCT_PROPERTY, 1);
        put_node(p, at, type, 1);
        put_node(p, at, owner, 0);
    }
    put_word(p, at, size);
    p[(*at)++] = flags;
    if (flags & HAS_GUID) {
        memcpy(p + *at, GPropertyGuid, sizeof(GPropertyGuid));
        *at += sizeof(GPropertyGuid);
    }
    const size_t offset = *at;
    if (size != 0) {
        memcpy(p + *at, value, size);
        *at += size;
    }
    return offset;
}

enum scenario {
    FULL_DOUBLE,
    FULL_FLOAT,
    MISSING_AND_SKIPPED,
    DUPLICATE,
    WRONG_PRECISION,
    WRONG_NAMESPACE,
    OUTER_NATIVE,
    UNKNOWN_NESTED_FLAGS,
    WRONG_VARIANT,
    NATIVE_MEMBER_MISSING,
    MISSING_INNER_NONE,
    TRAILING_INNER_BYTES
};

struct fixture {
    uint8_t payload[PAYLOAD_LIMIT];
    uasset_tagged_stream_range range;
    size_t size;
    size_t translation;
};

/** Place one tagged transform after a well-framed opaque sibling and wrap
 * it with export bytes outside the declared class stream. */
static struct fixture fixture_for(enum scenario scenario) {
    uint8_t nested[PAYLOAD_LIMIT] = {0};
    size_t n = 0, at = 0;
    const int is_float = scenario == FULL_FLOAT;
    const uint32_t vec_type = is_float ? N_VECTOR3F : N_VECTOR;
    const uint32_t quat_type = is_float ? N_QUAT4F : N_QUAT;
    const uint32_t vec_size = is_float ? VECTOR32 : VECTOR64;
    const uint32_t rot_size = is_float || scenario == WRONG_PRECISION ? ROTATION32 : ROTATION64;

    if (scenario != MISSING_AND_SKIPPED)
        put_tag(nested, &n, N_SCALE, vec_type, N_CORE, NATIVE, is_float ? GScale32 : GScale64,
                vec_size);
    put_tag(nested, &n, N_EXTRA, N_OPAQUE, N_CORE,
            scenario == UNKNOWN_NESTED_FLAGS ? UNKNOWN_FLAG : 0, GOpaque, sizeof(GOpaque));
    put_tag(nested, &n, N_ROTATION, scenario == WRONG_VARIANT ? N_QUAT4F : quat_type,
            scenario == WRONG_NAMESPACE ? N_NOT_CORE : N_CORE,
            scenario == NATIVE_MEMBER_MISSING ? HAS_GUID : NATIVE | HAS_GUID,
            rot_size == ROTATION32 ? GRotation32 : GRotation64, rot_size);
    const size_t translation = put_tag(nested, &n, N_TRANSLATION, vec_type, N_CORE,
                                       scenario == MISSING_AND_SKIPPED ? SKIP : NATIVE,
                                       is_float ? GTranslation32 : GTranslation64,
                                       scenario == MISSING_AND_SKIPPED ? 0 : vec_size);
    if (scenario == DUPLICATE)
        put_tag(nested, &n, N_TRANSLATION, N_VECTOR, N_CORE, NATIVE, GTranslation64, VECTOR64);
    if (scenario != MISSING_INNER_NONE)
        put_name(nested, &n, N_NONE);
    if (scenario == TRAILING_INNER_BYTES)
        nested[n++] = SUFFIX;

    struct fixture f = {0};
    f.payload[at++] = PREFIX;
    f.range.offset = at;
    f.range.class_stream = 1;
    f.payload[at++] = 0; /* Root class control byte; nested transform has no such byte. */
    put_tag(f.payload, &at, N_EXTRA, N_OPAQUE, N_CORE, 0, GOpaque, sizeof(GOpaque));
    const size_t nested_at =
        put_tag(f.payload, &at, N_PROPERTY, is_float ? N_TRANSFORM3F : N_TRANSFORM, N_CORE,
                scenario == OUTER_NATIVE ? NATIVE | HAS_GUID : HAS_GUID, nested, (uint32_t)n);
    put_name(f.payload, &at, N_NONE);
    f.range.length = at - f.range.offset;
    f.payload[at++] = SUFFIX;
    f.size = at;
    f.translation = nested_at + translation;
    return f;
}

/** Build a programmatic test package, persist and reopen it before decoding. */
static uasset_package* open_fixture(const struct fixture* f) {
    uasset_error error;
    uasset_package* p = uasset_package_create(&error);
    uasset_import_info imp = {0};
    uasset_export_info exp = {0};
    uint8_t* bytes = NULL;
    size_t size = 0;
    uint32_t index = 0;
#define REQUIRE_BUILD(e)                                                                           \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            CHECK(e);                                                                              \
            goto bad;                                                                              \
        }                                                                                          \
    } while (0)
    REQUIRE_BUILD(p != NULL);
    for (uint32_t i = 0; i < N_COUNT; ++i) {
        const uasset_status status = uasset_package_add_name(p, GNames[i], &index, &error);
        REQUIRE_BUILD(status == UASSET_OK && index == i);
    }
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    uasset_status status = uasset_package_add_import(p, &imp, &index, &error);
    REQUIRE_BUILD(status == UASSET_OK && index == 0);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    status = uasset_package_add_import(p, &imp, &index, &error);
    REQUIRE_BUILD(status == UASSET_OK && index == 1);
    exp.class_index = -2;
    exp.object_name.index = N_EXPORT;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = (int64_t)f->range.offset;
    exp.script_serialization_end_offset = (int64_t)(f->range.offset + f->range.length);
    status = uasset_package_add_export(p, &exp, f->payload, f->size, &index, &error);
    REQUIRE_BUILD(status == UASSET_OK && index == 0);
    status = uasset_package_write_memory(p, NULL, &bytes, &size, &error);
    REQUIRE_BUILD(status == UASSET_OK);
    uasset_package_release(p);
    p = uasset_package_open_memory(bytes, size, NULL, &error);
    uasset_buffer_release(bytes);
    CHECK(p != NULL);
    return p;
bad:
    uasset_buffer_release(bytes);
    uasset_package_release(p);
    return NULL;
#undef REQUIRE_BUILD
}

static void payload_equals(uasset_package* p, const struct fixture* f) {
    const uint8_t* bytes = NULL;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(p, 0, &bytes, &size, NULL) == UASSET_OK &&
          bytes != NULL && size == f->size && !memcmp(bytes, f->payload, size));
}

/** Reordered named members, exact raw float bits and a precise safe write. */
static void full_double_edit(void) {
    struct fixture f = fixture_for(FULL_DOUBLE);
    uasset_package* p = open_fixture(&f);
    if (!p)
        return;
    uasset_tagged_transform_value v = {0};
    uasset_export_info exp = {0};
    CHECK(uasset_package_get_tagged_transform(p, &f.range, 1, &v, NULL) == UASSET_OK);
    CHECK(v.kind == UASSET_TAGGED_TRANSFORM);
    CHECK(v.present ==
          (UASSET_TRANSFORM_ROTATION | UASSET_TRANSFORM_TRANSLATION | UASSET_TRANSFORM_SCALE3D));
    CHECK(v.rotation.kind == UASSET_FLOAT_STRUCT_QUAT &&
          v.rotation.component_width == UASSET_FLOAT_STRUCT_BINARY64 &&
          v.rotation.component_bits[0] == UINT64_C(0x8000000000000000) &&
          v.rotation.component_bits[3] == UINT64_C(0x3ff0000000000000));
    CHECK(v.translation.kind == UASSET_FLOAT_STRUCT_VECTOR &&
          v.translation.component_bits[1] == UINT64_C(0xc008000000000000));
    CHECK(v.scale3d.component_bits[2] == UINT64_C(0x4008000000000000));

    uasset_float_struct_value changed = v.translation;
    changed.component_width = UASSET_FLOAT_STRUCT_BINARY32;
    CHECK(uasset_package_set_tagged_transform_member(p, &f.range, 1, UASSET_TRANSFORM_TRANSLATION,
                                                     &changed,
                                                     NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    payload_equals(p, &f);
    changed.component_width = UASSET_FLOAT_STRUCT_BINARY64;
    changed.component_bits[0] = UINT64_C(0xc010000000000000);
    CHECK(uasset_package_set_tagged_transform_member(p, &f.range, 1, UASSET_TRANSFORM_TRANSLATION,
                                                     &changed, NULL) == UASSET_OK);
    memcpy(f.payload + f.translation, GNewX, sizeof(GNewX));
    uint8_t* saved = NULL;
    size_t saved_size = 0;
    CHECK(uasset_package_write_memory(p, NULL, &saved, &saved_size, NULL) == UASSET_OK);
    uasset_package_release(p);
    p = uasset_package_open_memory(saved, saved_size, NULL, NULL);
    uasset_buffer_release(saved);
    CHECK(p != NULL);
    if (!p)
        return;
    payload_equals(p, &f);
    CHECK(uasset_package_get_tagged_transform(p, &f.range, 1, &v, NULL) == UASSET_OK &&
          v.translation.component_bits[0] == UINT64_C(0xc010000000000000));
    CHECK(uasset_package_get_export(p, 0, &exp, NULL) == UASSET_OK &&
          exp.script_serialization_start_offset == (int64_t)f.range.offset &&
          exp.script_serialization_end_offset == (int64_t)(f.range.offset + f.range.length));
    uasset_package_release(p);
}

static void absent_and_float(void) {
    const struct fixture absent = fixture_for(MISSING_AND_SKIPPED);
    uasset_package* p = open_fixture(&absent);
    if (!p)
        return;
    uasset_tagged_transform_value v;
    memset(&v, 0xcc, sizeof(v));
    CHECK(uasset_package_get_tagged_transform(p, &absent.range, 1, &v, NULL) == UASSET_OK &&
          v.present == UASSET_TRANSFORM_ROTATION && v.translation.kind == 0 && v.scale3d.kind == 0);
    CHECK(uasset_package_set_tagged_transform_member(p, &absent.range, 1,
                                                     UASSET_TRANSFORM_TRANSLATION, &v.rotation,
                                                     NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_tagged_transform_member(p, &absent.range, 1, UASSET_TRANSFORM_SCALE3D,
                                                     &v.rotation,
                                                     NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    payload_equals(p, &absent);
    uasset_package_release(p);

    const struct fixture single = fixture_for(FULL_FLOAT);
    p = open_fixture(&single);
    if (!p)
        return;
    CHECK(uasset_package_get_tagged_transform(p, &single.range, 1, &v, NULL) == UASSET_OK &&
          v.kind == UASSET_TAGGED_TRANSFORM3F && v.rotation.kind == UASSET_FLOAT_STRUCT_QUAT4F &&
          v.translation.kind == UASSET_FLOAT_STRUCT_VECTOR3F &&
          v.translation.component_width == UASSET_FLOAT_STRUCT_BINARY32 &&
          v.rotation.component_bits[0] == UINT64_C(0x80000000) &&
          v.translation.component_bits[1] == UINT64_C(0xc0400000) &&
          v.scale3d.component_bits[2] == UINT64_C(0x40400000));
    uasset_package_release(p);
}

static void rejected(enum scenario scenario, uasset_status expected) {
    const struct fixture f = fixture_for(scenario);
    uasset_package* p = open_fixture(&f);
    if (!p)
        return;
    uasset_tagged_transform_value v, before;
    uasset_float_struct_value replacement = {
        UASSET_FLOAT_STRUCT_VECTOR, UASSET_FLOAT_STRUCT_BINARY64, {0}};
    memset(&v, 0x41, sizeof(v));
    memcpy(&before, &v, sizeof(v));
    CHECK(uasset_package_get_tagged_transform(p, &f.range, 1, &v, NULL) == expected);
    CHECK(!memcmp(&v, &before, sizeof(v)));
    CHECK(uasset_package_set_tagged_transform_member(p, &f.range, 1, UASSET_TRANSFORM_TRANSLATION,
                                                     &replacement, NULL) == expected);
    payload_equals(p, &f);
    uasset_package_release(p);
}

int main(void) {
    full_double_edit();
    absent_and_float();
    rejected(DUPLICATE, UASSET_ERROR_MALFORMED_PROPERTY);
    rejected(WRONG_PRECISION, UASSET_ERROR_MALFORMED_PROPERTY);
    rejected(WRONG_NAMESPACE, UASSET_ERROR_UNSUPPORTED_OPERATION);
    rejected(OUTER_NATIVE, UASSET_ERROR_UNSUPPORTED_OPERATION);
    rejected(UNKNOWN_NESTED_FLAGS, UASSET_ERROR_UNSUPPORTED_OPERATION);
    rejected(WRONG_VARIANT, UASSET_ERROR_UNSUPPORTED_OPERATION);
    rejected(NATIVE_MEMBER_MISSING, UASSET_ERROR_UNSUPPORTED_OPERATION);
    rejected(MISSING_INNER_NONE, UASSET_ERROR_MALFORMED_PROPERTY);
    rejected(TRAILING_INNER_BYTES, UASSET_ERROR_MALFORMED_PROPERTY);
    return GFailures ? 1 : 0;
}
