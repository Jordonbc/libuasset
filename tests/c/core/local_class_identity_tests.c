// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/object_properties.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NONE, CORE, PACKAGE, CLASS, ENGINE, BGC, FUNCTION, OBJECT, HEALTH, INT_PROP, LOCAL, ASSET };
enum { ROOT = 1, TAG = 25, VALUE = 4, TERMINATOR = 8, MARKER = 4 };
enum { SCRIPT_END = ROOT + TAG + VALUE + TERMINATOR };
static const char* const names[] = {"None",           "/Script/CoreUObject",
                                    "Package",        "Class",
                                    "/Script/Engine", "BlueprintGeneratedClass",
                                    "Function",       "Object",
                                    "Health",         "IntProperty",
                                    "LocalClass",     "Asset"};

struct test_case {
    const char* label;
    int package, leaf, declared_class_package, declared_class, explicit_package, local_type;
    uasset_status expected;
};

static uasset_package* fixture(const struct test_case* test, uint32_t* export_index,
                               int outer_class_name) {
    uasset_package* fresh = uasset_package_create(NULL);
    if (!fresh) {
        return NULL;
    }
    uasset_package* loaded = NULL;
    size_t size = 0;
    uint8_t* bytes = NULL;
    uint32_t i = 0;
    for (; i < sizeof(names) / sizeof(names[0]); ++i) {
        uint32_t name = UINT32_MAX;
        if (uasset_package_add_name(fresh, names[i], &name, NULL) != UASSET_OK || name != i) {
            goto done;
        }
    }
    uasset_import_info package = {0};
    package.class_package.index = CORE;
    package.class_name.index = outer_class_name;
    package.object_name.index = test->package;
    if (uasset_package_add_import(fresh, &package, &i, NULL) != UASSET_OK || i != 0) {
        goto done;
    }
    uasset_import_info metaclass = {0};
    metaclass.class_package.index = test->declared_class_package;
    metaclass.class_name.index = test->declared_class;
    metaclass.object_name.index = test->leaf;
    metaclass.outer_index = test->explicit_package == 2 ? 0 : -1;
    metaclass.has_package_name = test->explicit_package != 0;
    metaclass.package_name.index = test->explicit_package ? test->package : NONE;
    if (uasset_package_add_import(fresh, &metaclass, &i, NULL) != UASSET_OK || i != 1) {
        goto done;
    }
    if (test->local_type) {
        uasset_export_info cls = {0};
        const uint8_t opaque[MARKER] = {0};
        cls.class_index = -2;
        cls.object_name.index = LOCAL;
        cls.first_export_dependency = -1;
        if (uasset_package_add_export(fresh, &cls, opaque, sizeof(opaque), &i, NULL) != UASSET_OK ||
            i != 0) {
            goto done;
        }
    }
    uasset_export_info asset = {0};
    asset.object_name.index = ASSET;
    asset.class_index = test->local_type ? 1 : -2;
    asset.first_export_dependency = -1;
    asset.script_serialization_end_offset = SCRIPT_END;
    const uint8_t wire[SCRIPT_END + MARKER] = {
        [ROOT] = HEALTH,
        [ROOT + 8] = INT_PROP,
        [ROOT + 20] = VALUE,
        [ROOT + TAG] = 42,
    };
    if (uasset_package_add_export(fresh, &asset, wire, sizeof(wire), export_index, NULL) !=
            UASSET_OK ||
        *export_index != (test->local_type ? 1U : 0U)) {
        goto done;
    }
    uasset_error error = {0};
    if (uasset_package_write_memory(fresh, NULL, &bytes, &size, &error) != UASSET_OK) {
        fprintf(stderr, "%s: fixture write: %s\n", test->label, error.message);
        goto done;
    }
    loaded = uasset_package_open_memory(bytes, size, NULL, &error);
    if (!loaded) {
        fprintf(stderr, "%s: fixture reopen: %s\n", test->label, error.message);
    }
done:
    uasset_buffer_release(bytes);
    uasset_package_release(fresh);
    return loaded;
}

static int verify_with_outer(const struct test_case* test, int outer_class_name) {
    uint32_t export_index = UINT32_MAX;
    uasset_package* loaded = fixture(test, &export_index, outer_class_name);
    if (!loaded) {
        return 0;
    }
    uasset_error e = {0};
    uasset_object_property_frame frame;
    uint8_t unchanged[sizeof(frame)];
    memset(&frame, 0xbe, sizeof(frame));
    memcpy(unchanged, &frame, sizeof(frame));
    uasset_tagged_property_list* tags = NULL;
    const uasset_status actual =
        uasset_package_read_export_properties(loaded, export_index, &frame, &tags, &e);
    int pass = actual == test->expected;
    if (pass && actual == UASSET_OK) {
        uasset_numeric_value v = {0};
        pass = tags && uasset_tagged_property_list_count(tags) == 1 &&
               frame.stream.length == SCRIPT_END &&
               frame.native_tail_offset == SCRIPT_END + MARKER &&
               uasset_package_get_numeric_property(loaded, &frame.stream, 0, &v, &e) == UASSET_OK &&
               v.kind == UASSET_NUMERIC_INT32 && v.value.i32 == 42;
    } else if (pass) {
        pass = !tags && e.code == actual && memcmp(unchanged, &frame, sizeof(frame)) == 0 &&
               strstr(e.message, "class cannot be proven") != NULL;
    }
    if (!pass) {
        fprintf(stderr, "%s: got %d (%s), expected %d with correct outputs\n", test->label,
                (int)actual, e.message, (int)test->expected);
    }
    uasset_tagged_property_list_release(tags);
    uasset_package_release(loaded);
    return pass;
}

static int verify(const struct test_case* test) {
    return verify_with_outer(test, PACKAGE);
}

int main(void) {
    const struct test_case cases[] = {
        {"ordinary imported Object", CORE, OBJECT, CORE, CLASS, 0, 0, UASSET_OK},
        {"local type via Core Class", CORE, CLASS, CORE, CLASS, 0, 1, UASSET_OK},
        {"local type via native BGC", ENGINE, BGC, CORE, CLASS, 0, 1, UASSET_OK},
        {"local type via explicitly packaged native BGC", ENGINE, BGC, CORE, CLASS, 1, 1,
         UASSET_OK},
        {"ordinary imported Object with explicit package and no outer", CORE, OBJECT, CORE, CLASS,
         2, 0, UASSET_OK},
        {"local type via path-identical Function", CORE, CLASS, CORE, FUNCTION, 0, 1,
         UASSET_ERROR_UNSUPPORTED_OPERATION},
        {"local type via path-identical Package", ENGINE, BGC, CORE, PACKAGE, 1, 1,
         UASSET_ERROR_UNSUPPORTED_OPERATION},
        {"local type via Class with wrong metaclass package", ENGINE, BGC, ENGINE, CLASS, 0, 1,
         UASSET_ERROR_UNSUPPORTED_OPERATION},
        {"direct exact-class spelling with a Function claim", CORE, CLASS, CORE, FUNCTION, 0, 0,
         UASSET_ERROR_UNSUPPORTED_OPERATION},
    };
    int ok = 1;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (!verify(&cases[i])) {
            ok = 0;
        }
    }
    const struct test_case wrong_outer = {"local type via BGC with wrong outer class identity",
                                          ENGINE,
                                          BGC,
                                          CORE,
                                          CLASS,
                                          0,
                                          1,
                                          UASSET_ERROR_UNSUPPORTED_OPERATION};
    if (!verify_with_outer(&wrong_outer, FUNCTION)) {
        ok = 0;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
