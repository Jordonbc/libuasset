// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

/** Exercise the write API as a C caller without relying on post-write verification. */
static int check_export(uasset_export_info entry, int valid, const char* path) {
    uasset_error error;
    uasset_package* package = uasset_package_create(&error);
    uint32_t name = 0, index = 0;
    uint8_t* bytes = NULL;
    size_t length = 0;
    uasset_write_options options;
    uasset_write_options_init(&options);
    options.verify_after_write = 0;
    if (package == NULL ||
        uasset_package_add_name(package, "TestClass", &name, &error) != UASSET_OK) {
        uasset_package_release(package);
        return 0;
    }
    entry.object_name.index = (int32_t)name;
    int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package, &class_index, &error) != UASSET_OK) {
        uasset_package_release(package);
        return 0;
    }
    entry.class_index = class_index;
    if (uasset_package_add_export(package, &entry, NULL, 0, &index, &error) != UASSET_OK) {
        uasset_package_release(package);
        return 0;
    }
    uasset_status status = uasset_package_write_memory(package, &options, &bytes, &length, &error);
    int ok = 0;
    if (valid && status == UASSET_OK && bytes != NULL && length > 0) {
        uasset_package* reopened = uasset_package_open_memory(bytes, length, NULL, &error);
        uasset_export_info restored;
        ok = reopened != NULL &&
             uasset_package_get_export(reopened, index, &restored, &error) == UASSET_OK &&
             restored.first_export_dependency == -1 &&
             restored.serialization_before_serialization_dependencies == 0 &&
             restored.create_before_serialization_dependencies == 0 &&
             restored.serialization_before_create_dependencies == 0 &&
             restored.create_before_create_dependencies == 0;
        uasset_package_release(reopened);
    } else if (!valid) {
        ok = status == UASSET_ERROR_MALFORMED_STRUCTURE && bytes == NULL && length == 0 &&
             strcmp(error.section, "export-table") == 0 &&
             strstr(error.message, "Export 0") != NULL;
        if (ok) {
            ok = uasset_package_write_file(package, path, &options, &error) ==
                 UASSET_ERROR_MALFORMED_STRUCTURE;
        }
    }
    if (!ok) {
        fprintf(stderr, "Unexpected write outcome: status=%d; %s\n", (int)status, error.message);
    }
    uasset_buffer_release(bytes);
    uasset_package_release(package);
    return ok;
}

/** Confirm an invalid write never replaces an existing destination. */
int main(int argc, char** argv) {
    if (argc != 2) {
        return EXIT_FAILURE;
    }
    const char marker[] = "existing destination";
    FILE* target = fopen(argv[1], "wb");
    if (target == NULL) {
        return EXIT_FAILURE;
    }
    size_t written = fwrite(marker, 1, sizeof(marker), target);
    if (fclose(target) != 0 || written != sizeof(marker)) {
        return EXIT_FAILURE;
    }

    uasset_export_info good = {0};
    good.first_export_dependency = -1;
    const uasset_export_info invalid[] = {
        {.first_export_dependency = 0},
        {.first_export_dependency = -1, .serialization_before_serialization_dependencies = 1},
        {.first_export_dependency = -1, .create_before_serialization_dependencies = 1},
        {.first_export_dependency = -1, .serialization_before_create_dependencies = 1},
        {.first_export_dependency = -1, .create_before_create_dependencies = 1},
    };
    int ok = check_export(good, 1, argv[1]);
    for (size_t index = 0; index < sizeof(invalid) / sizeof(invalid[0]); ++index) {
        if (!check_export(invalid[index], 0, argv[1])) {
            ok = 0;
        }
    }
    target = fopen(argv[1], "rb");
    if (target == NULL) {
        return EXIT_FAILURE;
    }
    char actual[sizeof(marker)];
    ok = ok && fread(actual, 1, sizeof(actual), target) == sizeof(actual) &&
         memcmp(actual, marker, sizeof(actual)) == 0 && fgetc(target) == EOF;
    fclose(target);
    remove(argv[1]);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
