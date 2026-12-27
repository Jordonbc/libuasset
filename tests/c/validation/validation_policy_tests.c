// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

static int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

typedef struct wire {
    uint8_t bytes[256];
    size_t pos;
} wire;

static void put_u32(wire* out, uint32_t value) {
    unsigned int i = 0U;
    for (i = 0U; i < 4U; ++i) {
        out->bytes[out->pos++] = (uint8_t)((value >> (8U * i)) & 0xFFU);
    }
}

static void put_i32(wire* out, int32_t value) {
    put_u32(out, (uint32_t)value);
}

static void put_name(wire* out, uint32_t index) {
    put_u32(out, index);
    put_u32(out, 0U);
}

static void put_type(wire* out, uint32_t name, uint32_t child_count) {
    put_name(out, name);
    put_u32(out, child_count);
}

static void build_duplicate_map_stream(wire* out, uint32_t map_property, uint32_t int_property,
                                       uint32_t map_name) {
    out->pos = 0U;
    out->bytes[out->pos++] = 0U;
    put_name(out, map_name);
    put_type(out, map_property, 2U);
    put_type(out, int_property, 0U);
    put_type(out, int_property, 0U);
    put_i32(out, 24);
    out->bytes[out->pos++] = 0U;
    put_i32(out, 0);
    put_i32(out, 2);
    put_i32(out, 1);
    put_i32(out, 2);
    put_i32(out, 1);
    put_i32(out, 3);
    put_name(out, 0U);
}

static int has_duplicate_map_diagnostic(uasset_package* package) {
    uint32_t index = 0U;
    for (index = 0U; index < uasset_package_diagnostic_count(package); ++index) {
        uasset_diagnostic_info info;
        uasset_string category;
        uasset_string section;
        uasset_string message;
        memset(&info, 0, sizeof(info));
        memset(&category, 0, sizeof(category));
        memset(&section, 0, sizeof(section));
        memset(&message, 0, sizeof(message));
        if (uasset_package_get_diagnostic_detail(package, index, &info, &category, &section,
                                                 &message, NULL) == UASSET_OK &&
            message.data != NULL && message.length > 0U &&
            strstr(message.data, "Duplicate map key") != NULL) {
            uasset_string_release(&category);
            uasset_string_release(&section);
            uasset_string_release(&message);
            return 1;
        }
        uasset_string_release(&category);
        uasset_string_release(&section);
        uasset_string_release(&message);
    }
    return 0;
}

static int build_duplicate_map_package(uint8_t** out_bytes, size_t* out_size) {
    const char* names[] = {"MapProperty", "IntProperty", "Map"};
    uint32_t name_indices[3];
    uint32_t index = 0U;
    uint32_t i = 0U;
    int32_t class_index = 0;
    uasset_export_info export_info;
    wire stream;
    uasset_error error;
    uint8_t* written = NULL;
    size_t written_size = 0U;
    uasset_package* package = NULL;
    memset(&error, 0, sizeof(error));
    memset(name_indices, 0, sizeof(name_indices));
    package = uasset_package_create(&error);
    if (package == NULL) {
        return 0;
    }
    for (i = 0U; i < 3U; ++i) {
        if (uasset_package_add_name(package, names[i], &name_indices[i], &error) != UASSET_OK) {
            uasset_package_release(package);
            return 0;
        }
    }
    if (uasset_test_add_object_class_import(package, &class_index, &error) != UASSET_OK) {
        uasset_package_release(package);
        return 0;
    }
    build_duplicate_map_stream(&stream, name_indices[0], name_indices[1], name_indices[2]);
    memset(&export_info, 0, sizeof(export_info));
    export_info.class_index = class_index;
    export_info.object_name.index = 0;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = (int64_t)stream.pos;
    if (uasset_package_add_export(package, &export_info, stream.bytes, stream.pos, &index,
                                  &error) != UASSET_OK) {
        uasset_package_release(package);
        return 0;
    }
    if (uasset_package_write_memory(package, NULL, &written, &written_size, &error) != UASSET_OK ||
        written == NULL) {
        uasset_package_release(package);
        return 0;
    }
    uasset_package_release(package);
    *out_bytes = written;
    *out_size = written_size;
    return 1;
}

static void test_open_validation_modes(void) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    CHECK(build_duplicate_map_package(&bytes, &size));
    if (bytes == NULL) {
        return;
    }
    {
        uasset_package* package = uasset_package_open_memory(bytes, size, NULL, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            CHECK(has_duplicate_map_diagnostic(package));
            uasset_package_release(package);
        }
    }
    {
        uasset_open_options options;
        uasset_package* package = NULL;
        uasset_open_options_init(&options);
        options.validation_mode = (uint8_t)UASSET_VALIDATION_MODE_STRICT;
        package = uasset_package_open_memory(bytes, size, &options, &error);
        CHECK(package == NULL);
        CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(strcmp(error.category, "malformed-property") == 0);
        CHECK(strcmp(error.section, "property-values") == 0);
        CHECK(strcmp(error.path, "export[0].Map") == 0);
        CHECK(strcmp(error.limit, "unique-map-key") == 0);
        CHECK(error.has_offset == 1U && error.offset != 0U);
        CHECK(error.no_output == 1U);
        CHECK(strstr(error.message, "Duplicate map key") != NULL);
    }
    {
        uasset_open_options options;
        uasset_package* package = NULL;
        uasset_open_options_init(&options);
        options.validation_mode = (uint8_t)UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS;
        package = uasset_package_open_memory(bytes, size, &options, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            CHECK(!has_duplicate_map_diagnostic(package));
            uasset_package_release(package);
        }
    }
    {
        uasset_open_options options;
        uasset_package* package = NULL;
        uasset_open_options_init(&options);
        options.validation_mode = 99U;
        package = uasset_package_open_memory(bytes, size, &options, &error);
        CHECK(package == NULL);
        CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(strcmp(error.category, "invalid-argument") == 0);
        CHECK(error.no_output == 1U);
    }
    {
        uasset_open_options options;
        uasset_package* package = NULL;
        uasset_open_options_init(&options);
        options.struct_size = (uint32_t)(sizeof(uasset_open_options) - 1U);
        package = uasset_package_open_memory(bytes, size, &options, &error);
        CHECK(package == NULL);
        CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(strcmp(error.category, "invalid-argument") == 0);
    }
    uasset_buffer_release(bytes);
}

int main(void) {
    test_open_validation_modes();
    if (GFailures == 0) {
        printf("[PASS] integration.c.validation_policy\n");
        return 0;
    }
    fprintf(stderr, "%d validation policy check(s) failed\n", GFailures);
    return 1;
}
