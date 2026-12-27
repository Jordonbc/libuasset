// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/scalar_property.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum name_id {
    NONE,
    CORE,
    PACKAGE,
    CLASS,
    OBJECT,
    ASSET,
    INT_TYPE,
    BOOL_TYPE,
    NAME_TYPE,
    FLOAT_TYPE,
    MYSTERY_TYPE,
    OLD_NAME,
    NEW_NAME,
    HEALTH,
    ALIVE,
    LABEL,
    SPEED,
    UNKNOWN,
    SKIPPED,
    NATIVE,
    MALFORMED,
    PARAMETERIZED,
    NUMBERED,
    BAD_NAME,
};
enum ordinal {
    HEALTH_TAG,
    ALIVE_TAG,
    LABEL_TAG,
    SPEED_TAG,
    UNKNOWN_TAG,
    SKIPPED_TAG,
    NATIVE_TAG,
    MALFORMED_TAG,
    PARAMETERIZED_TAG,
    NUMBERED_TAG,
    BAD_NAME_TAG,
};
enum {
    HAS_ARRAY_INDEX = 1,
    HAS_PROPERTY_GUID = 2,
    HAS_NATIVE_VALUE = 8,
    TRUE_BOOL = 16,
    IS_SKIPPED = 32,
};

static const char* const GNames[] = {
    "None",
    "/Script/CoreUObject",
    "Package",
    "Class",
    "Object",
    "Asset",
    "IntProperty",
    "BoolProperty",
    "NameProperty",
    "FloatProperty",
    "UnresolvedProperty",
    "Before",
    "After",
    "Health",
    "Alive",
    "Label",
    "Speed",
    "Unknown",
    "Skipped",
    "Native",
    "Malformed",
    "Parameterized",
    "Numbered",
    "BadName",
};

static unsigned GFailures;
#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            fprintf(stderr, "line %d failed: %s\n", __LINE__, #expr);                              \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

struct fixture {
    uint8_t wire[512];
    size_t used, begin, end;
    size_t health_guid, health_value, alive_flags, label_value, speed_value;
};

static void put32(uint8_t* dest, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) {
        dest[i] = (uint8_t)(n >> (8U * i));
    }
}

static void push32(struct fixture* f, uint32_t n) {
    put32(f->wire + f->used, n);
    f->used += 4;
}

// UE5.9 synthetic tag header: property FName, complete type node tree,
// declared Size, and flags. Returns the position of the exact flag byte.
static size_t tag(struct fixture* f, uint32_t name, uint32_t type, uint32_t type_number,
                  uint32_t width, uint8_t flags, int parameter) {
    push32(f, name);
    push32(f, 0);
    push32(f, type);
    push32(f, type_number);
    push32(f, parameter ? 1U : 0U);
    if (parameter) {
        push32(f, NAME_TYPE);
        push32(f, 0);
        push32(f, 0);
    }
    push32(f, width);
    const size_t flag = f->used;
    f->wire[f->used++] = flags;
    if ((flags & HAS_ARRAY_INDEX) != 0) {
        push32(f, 3);
    }
    return flag;
}

static void make_wire(struct fixture* f) {
    f->wire[f->used++] = 0xee;
    f->wire[f->used++] = 0xfd;
    f->begin = f->used;
    f->wire[f->used++] = 0; // Modern root class control.
    const size_t health_flags = tag(f, HEALTH, INT_TYPE, 0, 4, HAS_PROPERTY_GUID, 0);
    f->health_guid = health_flags + 1;
    push32(f, 0x01020304U);
    push32(f, 0x11121314U);
    push32(f, 0x21222324U);
    push32(f, 0x31323334U);
    f->health_value = f->used;
    push32(f, 0x12345678U);
    f->alive_flags = tag(f, ALIVE, BOOL_TYPE, 0, 0, HAS_ARRAY_INDEX | TRUE_BOOL, 0);
    tag(f, LABEL, NAME_TYPE, 0, 8, 0, 0);
    f->label_value = f->used;
    push32(f, OLD_NAME);
    push32(f, (uint32_t)-7);
    tag(f, SPEED, FLOAT_TYPE, 0, 4, 0, 0);
    f->speed_value = f->used;
    push32(f, 0x80000000U); // IEEE negative zero, not an absent value.
    tag(f, UNKNOWN, MYSTERY_TYPE, 0, 4, 0, 0);
    push32(f, 0xcafebabeU);
    tag(f, SKIPPED, INT_TYPE, 0, 0, IS_SKIPPED, 0);
    tag(f, NATIVE, INT_TYPE, 0, 4, HAS_NATIVE_VALUE, 0);
    push32(f, 0x88776655U);
    tag(f, MALFORMED, INT_TYPE, 0, 3, 0, 0);
    f->wire[f->used++] = 0x11;
    f->wire[f->used++] = 0x22;
    f->wire[f->used++] = 0x33;
    tag(f, PARAMETERIZED, INT_TYPE, 0, 4, 0, 1);
    push32(f, 13);
    tag(f, NUMBERED, INT_TYPE, 1, 4, 0, 0);
    push32(f, 17);
    tag(f, BAD_NAME, NAME_TYPE, 0, 8, 0, 0);
    push32(f, 99);
    push32(f, 0);
    push32(f, NONE);
    push32(f, 0); // Exact None terminator.
    f->end = f->used;
    push32(f, 0);              // UObject lazy annotation marker (separate from the stream).
    f->wire[f->used++] = 0xdb; // Opaque tail.
}

static uasset_package* save_reopen(uasset_package* source) {
    uasset_error error = {0};
    uint8_t* serialized = NULL;
    size_t size = 0;
    if (uasset_package_write_memory(source, NULL, &serialized, &size, &error) != UASSET_OK) {
        fprintf(stderr, "fixture write: %s\n", error.message);
        return NULL;
    }
    uasset_open_options verify;
    uasset_open_options_init(&verify);
    verify.verify_saved_hash = 1;
    uasset_package* loaded = uasset_package_open_memory(serialized, size, &verify, &error);
    uasset_buffer_release(serialized);
    if (!loaded) {
        fprintf(stderr, "fixture reopen: %s\n", error.message);
    }
    return loaded;
}

static uasset_package* open_fixture(const struct fixture* f) {
    uasset_package* source = uasset_package_create(NULL);
    uasset_package* loaded = NULL;
    if (!source) {
        return NULL;
    }
    for (size_t i = 0; i < sizeof(GNames) / sizeof(GNames[0]); ++i) {
        uint32_t name = UINT32_MAX;
        if (uasset_package_add_name(source, GNames[i], &name, NULL) != UASSET_OK || name != i) {
            goto done;
        }
    }
    uasset_import_info import = {0};
    uint32_t index = UINT32_MAX;
    import.class_package.index = CORE;
    import.class_name.index = PACKAGE;
    import.object_name.index = CORE;
    if (uasset_package_add_import(source, &import, &index, NULL) != UASSET_OK || index != 0) {
        goto done;
    }
    import.class_name.index = CLASS;
    import.outer_index = -1;
    import.object_name.index = OBJECT;
    if (uasset_package_add_import(source, &import, &index, NULL) != UASSET_OK || index != 1) {
        goto done;
    }
    uasset_export_info info = {0};
    info.class_index = -2;
    info.object_name.index = ASSET;
    info.first_export_dependency = -1;
    info.script_serialization_start_offset = (int64_t)f->begin;
    info.script_serialization_end_offset = (int64_t)f->end;
    if (uasset_package_add_export(source, &info, f->wire, f->used, &index, NULL) == UASSET_OK &&
        index == 0) {
        loaded = save_reopen(source);
    }
done:
    uasset_package_release(source);
    return loaded;
}

static int payload_is(uasset_package* p, const struct fixture* f) {
    const uint8_t* wire = NULL;
    size_t size = 0;
    return uasset_package_get_export_payload(p, 0, &wire, &size, NULL) == UASSET_OK && wire &&
           size == f->used && memcmp(wire, f->wire, size) == 0;
}

static int read_info(uasset_package* p, uint32_t ordinal, uasset_scalar_property_info* info,
                     uasset_scalar_property_snapshot** snapshot) {
    return uasset_package_read_export_scalar(p, 0, ordinal, snapshot, NULL) == UASSET_OK &&
           uasset_scalar_property_snapshot_get_info(*snapshot, info, NULL) == UASSET_OK;
}

static void unsupported_stays_unmodified(uasset_package* p, const struct fixture* f,
                                         uasset_scalar_property_snapshot* fallback) {
    const struct {
        uint32_t exp, ord;
        uasset_status expected;
    } cases[] = {
        {0, UNKNOWN_TAG, UASSET_ERROR_UNSUPPORTED_OPERATION},
        {0, SKIPPED_TAG, UASSET_ERROR_UNSUPPORTED_OPERATION},
        {0, NATIVE_TAG, UASSET_ERROR_UNSUPPORTED_OPERATION},
        {0, MALFORMED_TAG, UASSET_ERROR_MALFORMED_PROPERTY},
        {0, PARAMETERIZED_TAG, UASSET_ERROR_UNSUPPORTED_OPERATION},
        {0, NUMBERED_TAG, UASSET_ERROR_UNSUPPORTED_OPERATION},
        {0, BAD_NAME_TAG, UASSET_ERROR_MALFORMED_PROPERTY},
        {0, UINT32_MAX, UASSET_ERROR_INVALID_ARGUMENT},
        {UINT32_MAX, 0, UASSET_ERROR_INVALID_ARGUMENT},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        uasset_scalar_property_snapshot* out = fallback;
        uasset_error error = {0};
        const uasset_status got =
            uasset_package_read_export_scalar(p, cases[i].exp, cases[i].ord, &out, &error);
        if (got != cases[i].expected) {
            fprintf(stderr, "ordinal %u got %d (%s), expected %d\n", cases[i].ord, (int)got,
                    error.message, (int)cases[i].expected);
        }
        CHECK(got == cases[i].expected && error.code == got && out == fallback && payload_is(p, f));
        if (out != fallback) {
            uasset_scalar_property_snapshot_release(out);
        }
    }
    uasset_scalar_property_info untouched;
    uint8_t before[sizeof(untouched)];
    memset(&untouched, 0x7f, sizeof(untouched));
    memcpy(before, &untouched, sizeof(before));
    CHECK(uasset_scalar_property_snapshot_get_info(NULL, &untouched, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(before, &untouched, sizeof(before)) == 0);
}

static void stale_tag_identity(uasset_package* p, const struct fixture* f, int guid_only) {
    uasset_scalar_property_info info = {0};
    uasset_scalar_property_snapshot* snapshot = NULL;
    const int found = read_info(p, HEALTH_TAG, &info, &snapshot);
    CHECK(found && info.tag.tag_offset + 4 <= f->used);
    if (found && info.tag.tag_offset + 4 <= f->used) {
        struct fixture changed = *f;
        if (guid_only) {
            // Same public tag identity, layout, and value; only GUID bytes differ.
            changed.wire[changed.health_guid] ^= 1U;
        } else {
            put32(changed.wire + (size_t)info.tag.tag_offset, NEW_NAME);
        }
        CHECK(uasset_package_set_export_payload(p, 0, changed.wire, changed.used,
                                                (int64_t)changed.begin, (int64_t)changed.end,
                                                NULL) == UASSET_OK);
        info.value.value.numeric.value.i32 = 99;
        CHECK(uasset_package_set_export_scalar(p, snapshot, &info.value, NULL) ==
                  UASSET_ERROR_PRESERVATION &&
              payload_is(p, &changed));
        CHECK(uasset_package_set_export_payload(p, 0, f->wire, f->used, (int64_t)f->begin,
                                                (int64_t)f->end, NULL) == UASSET_OK &&
              payload_is(p, f));
    }
    uasset_scalar_property_snapshot_release(snapshot);
}

int main(void) {
    struct fixture expected = {0};
    make_wire(&expected);
    uasset_package* p = open_fixture(&expected);
    uasset_package* other = open_fixture(&expected);
    if (!p || !other) {
        uasset_package_release(p);
        uasset_package_release(other);
        return EXIT_FAILURE;
    }
    uasset_scalar_property_info health = {0}, alive = {0}, label = {0}, speed = {0};
    uasset_scalar_property_snapshot *health_snapshot = NULL, *alive_snapshot = NULL;
    uasset_scalar_property_snapshot *label_snapshot = NULL, *speed_snapshot = NULL;
    CHECK(read_info(p, HEALTH_TAG, &health, &health_snapshot) &&
          health.struct_size == sizeof(health) && health.export_index == 0 &&
          health.ordinal == HEALTH_TAG && health.tag.name.index == HEALTH &&
          health.tag.root_type.index == INT_TYPE &&
          health.value.kind == UASSET_SCALAR_PROPERTY_NUMERIC &&
          health.value.value.numeric.kind == UASSET_NUMERIC_INT32 &&
          health.value.value.numeric.value.i32 == 0x12345678);
    CHECK(read_info(p, ALIVE_TAG, &alive, &alive_snapshot) &&
          alive.value.kind == UASSET_SCALAR_PROPERTY_BOOL && alive.tag.has_array_index &&
          alive.tag.array_index == 3 && alive.value.value.boolean == 1);
    CHECK(read_info(p, LABEL_TAG, &label, &label_snapshot) &&
          label.value.kind == UASSET_SCALAR_PROPERTY_NAME &&
          label.value.value.name.index == OLD_NAME && label.value.value.name.number == -7);
    CHECK(read_info(p, SPEED_TAG, &speed, &speed_snapshot) &&
          speed.value.kind == UASSET_SCALAR_PROPERTY_NUMERIC &&
          speed.value.value.numeric.kind == UASSET_NUMERIC_FLOAT);
    uint32_t raw_speed = 0;
    memcpy(&raw_speed, &speed.value.value.numeric.value.f32, sizeof(raw_speed));
    CHECK(raw_speed == 0x80000000U);
    unsupported_stays_unmodified(p, &expected, health_snapshot);

    health.value.value.numeric.value.i32 = 99;
    CHECK(uasset_package_set_export_scalar(other, health_snapshot, &health.value, NULL) ==
              UASSET_ERROR_PRESERVATION &&
          payload_is(other, &expected));
    stale_tag_identity(other, &expected, 0);
    stale_tag_identity(other, &expected, 1);
    uasset_package_release(other);
    uasset_scalar_property_value wrong = health.value;
    wrong.value.numeric.kind = UASSET_NUMERIC_FLOAT;
    CHECK(uasset_package_set_export_scalar(p, health_snapshot, &wrong, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          payload_is(p, &expected));
    CHECK(uasset_package_set_export_scalar(p, health_snapshot, &health.value, NULL) == UASSET_OK);
    put32(expected.wire + expected.health_value, 99);
    CHECK(payload_is(p, &expected));
    health.value.value.numeric.value.i32 = 100;
    CHECK(uasset_package_set_export_scalar(p, health_snapshot, &health.value, NULL) ==
              UASSET_ERROR_PRESERVATION &&
          payload_is(p, &expected));

    alive.value.value.boolean = 0;
    CHECK(uasset_package_set_export_scalar(p, alive_snapshot, &alive.value, NULL) == UASSET_OK);
    expected.wire[expected.alive_flags] &= (uint8_t)~TRUE_BOOL;
    const uasset_scalar_property_value before_label = label.value;
    label.value.value.name.number = -19;
    CHECK(uasset_package_set_export_scalar(p, label_snapshot, &label.value, NULL) == UASSET_OK);
    put32(expected.wire + expected.label_value + 4, (uint32_t)-19);
    CHECK(uasset_package_set_export_scalar(p, label_snapshot, &before_label, NULL) ==
              UASSET_ERROR_PRESERVATION &&
          payload_is(p, &expected));
    uasset_scalar_property_snapshot_release(label_snapshot);
    label_snapshot = NULL;
    CHECK(read_info(p, LABEL_TAG, &label, &label_snapshot));
    label.value.value.name = (uasset_name_ref){NEW_NAME, -19};
    CHECK(uasset_package_set_export_scalar(p, label_snapshot, &label.value, NULL) == UASSET_OK);
    put32(expected.wire + expected.label_value, NEW_NAME);
    put32(expected.wire + expected.label_value + 4, (uint32_t)-19);

    const uasset_scalar_property_value stale_speed = speed.value;
    speed.value.value.numeric.value.f32 = 0.0f;
    CHECK(uasset_package_set_export_scalar(p, speed_snapshot, &speed.value, NULL) == UASSET_OK);
    put32(expected.wire + expected.speed_value, 0);
    CHECK(uasset_package_set_export_scalar(p, speed_snapshot, &stale_speed, NULL) ==
              UASSET_ERROR_PRESERVATION &&
          payload_is(p, &expected)); // -0 vs +0.
    uasset_scalar_property_snapshot_release(speed_snapshot);
    speed_snapshot = NULL;
    CHECK(read_info(p, SPEED_TAG, &speed, &speed_snapshot));
    const uint32_t nan_bits = 0x7fc10203U;
    memcpy(&speed.value.value.numeric.value.f32, &nan_bits, sizeof(nan_bits));
    CHECK(uasset_package_set_export_scalar(p, speed_snapshot, &speed.value, NULL) == UASSET_OK);
    put32(expected.wire + expected.speed_value, nan_bits);
    uasset_scalar_property_snapshot_release(speed_snapshot);
    speed_snapshot = NULL;
    CHECK(read_info(p, SPEED_TAG, &speed, &speed_snapshot) &&
          uasset_package_set_export_scalar(p, speed_snapshot, &speed.value, NULL) == UASSET_OK &&
          payload_is(p, &expected)); // Identical NaN bits remain editable.

    uasset_package* rewritten = save_reopen(p);
    uasset_package_release(p);
    CHECK(rewritten && payload_is(rewritten, &expected));
    if (rewritten) {
        uasset_scalar_property_info captured = {0};
        CHECK(uasset_scalar_property_snapshot_get_info(speed_snapshot, &captured, NULL) ==
              UASSET_OK);
        CHECK(uasset_package_set_export_scalar(rewritten, speed_snapshot, &captured.value, NULL) ==
                  UASSET_ERROR_PRESERVATION &&
              payload_is(rewritten, &expected));
        uint32_t actual = 0;
        memcpy(&actual, &captured.value.value.numeric.value.f32, sizeof(actual));
        CHECK(actual == nan_bits);
        uasset_scalar_property_info final = {0};
        uasset_scalar_property_snapshot* final_snapshot = NULL;
        CHECK(read_info(rewritten, LABEL_TAG, &final, &final_snapshot) &&
              final.value.value.name.index == NEW_NAME && final.value.value.name.number == -19);
        uasset_scalar_property_snapshot_release(final_snapshot);
    }
    uasset_package_release(rewritten);
    uasset_scalar_property_snapshot_release(health_snapshot);
    uasset_scalar_property_snapshot_release(alive_snapshot);
    uasset_scalar_property_snapshot_release(label_snapshot);
    uasset_scalar_property_snapshot_release(speed_snapshot);
    return GFailures ? EXIT_FAILURE : EXIT_SUCCESS;
}
