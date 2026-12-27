// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/libuasset.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned failures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                        \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

static const uint8_t original[16] = {[13] = 1, 2, 3};
static const uint8_t edited[16] = {[13] = 4, 5, 6};
enum { SCRIPT_END = 9, WIRE_SCRIPT_FIELDS = 16 };

static void put_u64(uint8_t* dest, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) {
        dest[i] = (uint8_t)(value >> (8U * i));
    }
}

static size_t export_table_end(uasset_package* package) {
    for (uint32_t i = 0; i < uasset_package_section_count(package); ++i) {
        uasset_string name = {0};
        uasset_section_info section = {0};
        if (uasset_package_get_section(package, i, &name, &section, NULL) != UASSET_OK) {
            return 0;
        }
        int match = name.data && strcmp(name.data, "export table") == 0;
        uasset_string_release(&name);
        if (match && section.present) {
            return (size_t)section.end_offset;
        }
    }
    return 0;
}

static int payload_is(uasset_package* package, const uint8_t expected[16], int64_t start,
                      int64_t end) {
    const uint8_t* got = NULL;
    size_t size = 0;
    uasset_export_info export_info = {0};
    return uasset_package_get_export_payload(package, 0, &got, &size, NULL) == UASSET_OK && got &&
           size == sizeof(original) && memcmp(got, expected, size) == 0 &&
           uasset_package_get_export(package, 0, &export_info, NULL) == UASSET_OK &&
           export_info.script_serialization_start_offset == start &&
           export_info.script_serialization_end_offset == end && export_info.has_script_offsets;
}

static uasset_package* make_fixture(uasset_export_info* info) {
    uasset_package* package = uasset_package_create(NULL);
    if (!package) {
        return NULL;
    }
    uint32_t type = 0, name = 0;
    const char* names[] = {"None", "/Script/CoreUObject", "Package", "Class", "Object", "Fixture"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        CHECK(uasset_package_add_name(package, names[i], &name, NULL) == UASSET_OK && name == i);
    }
    uasset_import_info import = {0};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    CHECK(uasset_package_add_import(package, &import, &type, NULL) == UASSET_OK);
    import.class_name.index = 3;
    import.object_name.index = 4;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package, &import, &type, NULL) == UASSET_OK && type == 1);

    info->class_index = -2;
    info->object_name.index = (int32_t)name;
    info->first_export_dependency = -1;
    return package;
}

int main(void) {
    uasset_export_info info = {0};
    uasset_error error = {0};
    const struct {
        int64_t start, end;
        const char* expected;
    } invalid[] = {
        {1, 1, "empty"},
        {-1, 2, "negative"},
        {2, -1, "negative"},
        {5, 2, "start offset exceeds"},
        {0, 17, "end offset exceeds"},
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        uasset_package* candidate = make_fixture(&info);
        if (!candidate) {
            return EXIT_FAILURE;
        }
        uint32_t export_index = UINT32_MAX;
        info.script_serialization_start_offset = invalid[i].start;
        info.script_serialization_end_offset = invalid[i].end;
        CHECK(uasset_package_add_export(candidate, &info, original, sizeof(original), &export_index,
                                        &error) == UASSET_ERROR_INVALID_ARGUMENT &&
              export_index == UINT32_MAX && uasset_package_export_count(candidate) == 0 &&
              strcmp(error.section, "export-table") == 0 &&
              strstr(error.message, invalid[i].expected) != NULL);
        uasset_package_release(candidate);
    }
    uasset_package* package = make_fixture(&info);
    if (!package) {
        return EXIT_FAILURE;
    }
    uint32_t index = UINT32_MAX;
    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = SCRIPT_END;
    CHECK(uasset_package_add_export(package, &info, original, sizeof(original), &index, &error) ==
              UASSET_OK &&
          index == 0 && payload_is(package, original, 0, SCRIPT_END));
    uint8_t* initial = NULL;
    size_t initial_size = 0;
    CHECK(uasset_package_write_memory(package, NULL, &initial, &initial_size, &error) == UASSET_OK);

    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        CHECK(uasset_package_set_export_payload(package, 0, edited, sizeof(edited),
                                                invalid[i].start, invalid[i].end,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT &&
              strstr(error.message, invalid[i].expected) != NULL &&
              payload_is(package, original, 0, SCRIPT_END));
    }
    uint8_t* unchanged = NULL;
    size_t unchanged_size = 0;
    CHECK(uasset_package_write_memory(package, NULL, &unchanged, &unchanged_size, &error) ==
              UASSET_OK &&
          initial && unchanged && initial_size == unchanged_size &&
          memcmp(initial, unchanged, initial_size) == 0);
    uasset_buffer_release(unchanged);

    if (initial) {
        uasset_package* loaded = uasset_package_open_memory(initial, initial_size, NULL, &error);
        CHECK(loaded && payload_is(loaded, original, 0, SCRIPT_END));
        size_t table_end = loaded ? export_table_end(loaded) : 0;
        uasset_package_release(loaded);
        CHECK(table_end >= WIRE_SCRIPT_FIELDS && table_end <= initial_size);
        if (table_end >= WIRE_SCRIPT_FIELDS && table_end <= initial_size) {
            // UE5.9 export row ends in the two signed 64-bit offsets. Patch
            // only their bytes in an independently acquired valid package;
            // public authoring no longer emits this malformed fixture.
            put_u64(initial + table_end - WIRE_SCRIPT_FIELDS, 1);
            put_u64(initial + table_end - 8, 1);
            uasset_open_options options;
            uasset_open_options_init(&options);
            options.verify_saved_hash = 0;
            uasset_package* corrupted =
                uasset_package_open_memory(initial, initial_size, &options, &error);
            CHECK(!corrupted && error.code == UASSET_ERROR_MALFORMED_STRUCTURE &&
                  strcmp(error.section, "export-table") == 0 && strstr(error.message, "empty"));
            uasset_package_release(corrupted);
        }
    }
    uasset_buffer_release(initial);

    CHECK(uasset_package_set_export_payload(package, 0, edited, sizeof(edited), 0, SCRIPT_END,
                                            &error) == UASSET_OK);
    uint8_t* new_bytes = NULL;
    size_t new_size = 0;
    CHECK(uasset_package_write_memory(package, NULL, &new_bytes, &new_size, &error) == UASSET_OK);
    uasset_package* reopened =
        new_bytes ? uasset_package_open_memory(new_bytes, new_size, NULL, &error) : NULL;
    CHECK(reopened && payload_is(reopened, edited, 0, SCRIPT_END));
    uasset_package_release(reopened);
    uasset_buffer_release(new_bytes);

    CHECK(uasset_package_set_export_payload(package, 0, edited, sizeof(edited), 0, 0, &error) ==
              UASSET_OK &&
          payload_is(package, edited, 0, 0)); /* explicit absent sentinel is still valid */
    uasset_package_release(package);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
