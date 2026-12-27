// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/capabilities.h>
#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/stream.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

typedef struct memory_reader {
    const uint8_t* data;
    size_t size;
    size_t position;
    size_t chunk;
    int fail;
} memory_reader;

typedef struct memory_writer {
    uint8_t* data;
    size_t size;
    size_t capacity;
    int fail;
    unsigned calls;
} memory_writer;

static int reader_read(void* user, uint8_t* destination, size_t capacity, size_t* out_read) {
    memory_reader* reader = (memory_reader*)user;
    if (reader->fail != 0)
        return 1;
    size_t limit = capacity < reader->chunk ? capacity : reader->chunk;
    const size_t remaining = reader->size - reader->position;
    if (limit > remaining)
        limit = remaining;
    if (limit != 0U)
        memcpy(destination, reader->data + reader->position, limit);
    reader->position += limit;
    *out_read = limit;
    return 0;
}

static int writer_write(void* user, const uint8_t* data, size_t size) {
    memory_writer* writer = (memory_writer*)user;
    writer->calls++;
    if (writer->fail != 0)
        return 1;
    if (size > writer->capacity)
        return 1;
    memcpy(writer->data, data, size);
    writer->size = size;
    return 0;
}

static void test_capabilities(void) {
    CHECK(UASSET_ABI_VERSION == 1U && UASSET_PACKAGE_INFO_VERSION == 1U);
    CHECK(uasset_abi_version() == UASSET_ABI_VERSION);
    CHECK(strcmp(uasset_abi_version_string(), "1") == 0);
    uasset_capabilities caps;
    memset(&caps, 0x5A, sizeof(caps));
    CHECK(uasset_library_get_capabilities(&caps, NULL) == UASSET_OK);
    CHECK(caps.struct_size == sizeof(caps) && caps.abi_version == UASSET_ABI_VERSION);
    CHECK(caps.file_format_version == UASSET_PACKAGE_INFO_VERSION);
    CHECK(caps.min_file_version_ue4 == 214 && caps.max_file_version_ue4 == 522);
    CHECK(caps.min_file_version_ue5 == 0 && caps.max_file_version_ue5 == 1018);
    CHECK(caps.max_licensee_version == 0);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_OPEN_STREAM) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_CONFIGURABLE_LIMITS) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_ORIGINAL_BYTES_VIEW) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_MAPPED_FILE_INPUT) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_UNKNOWN_RANGE_DESCRIPTORS) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_ERROR_SEVERITY) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_PROPERTY_LOOKUP) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_CLASS_SCHEMA_LAYOUTS) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_WORLD_PARTITION_NATIVE) != 0U);
    CHECK((caps.section_features & UASSET_CAP_SECTION_TRAILER_COMPRESSED_VALIDATION) != 0U);
    CHECK((caps.property_type_features & UASSET_CAP_PROPERTY_UNKNOWN_PRESERVATION) != 0U);
    CHECK((caps.property_type_features & UASSET_CAP_PROPERTY_FTEXT_CALLER_HOOKS) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_SCHEMA_LIST) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_LOCAL_BULK_PAYLOAD) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_METADATA_STRING_VIEWS) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_SECTION_INSPECTION) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_ALIGNMENT_INSPECTION) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_SEMANTIC_CONSISTENCY) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_DEPENDENCY_VALIDATION) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_VALIDATION_LAYERS) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_VALIDATION_SAVED_HASH) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_WORLD_OWNERSHIP_VALIDATION) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_FRAME_TIMING) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_STRING_WIRE_VALIDATION) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_BINARY_PRIMITIVES) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_ASSET_EXTENSION_READERS) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_ANIMATION_BLUEPRINT_READERS) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_ANIMATION_COMPRESSED_BOUNDS) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_WORLD_ACTOR_MEMBERS) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_TAGGED_STOCK_STRUCT) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_DATA_TABLE_INSPECTION) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_SUMMARY_METADATA) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_EXPORT_PREFIX_DETECTION) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_NAME_TABLE_DIAGNOSTICS) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_WORLD_PARTITION_REGISTRY_DISCOVERY) != 0U);
    CHECK((caps.package_features & UASSET_CAP_PACKAGE_ASSET_PRESERVATION_INSPECTION) != 0U);
    CHECK((caps.property_type_features & UASSET_CAP_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS) != 0U);
    CHECK((caps.property_type_features & UASSET_CAP_PROPERTY_ENUM_MEMBER_RESOLUTION) != 0U);
    CHECK((caps.property_type_features & UASSET_CAP_PROPERTY_STRUCT_IDENTITY_MAPPING) != 0U);
    CHECK((caps.property_type_features & UASSET_CAP_PROPERTY_ENUM_VALUE_RESOLUTION) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_BLUEPRINT_GRAPH_VALIDATION) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_WORLD_PARTITION_OFPA) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_EXTERNAL_SCHEMA_CONTEXT) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_WORLD_PARTITION_REFLECTED) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_DATA_LAYER_MEMBERSHIP_CONSISTENCY) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_RESOLVED_CLASS_SCHEMA) != 0U);
    CHECK((caps.struct_features & UASSET_CAP_STRUCT_CLASS_PROPERTY_RESOLUTION) != 0U);
    CHECK(caps.max_property_value_bytes == (8U << 20) && caps.max_property_nodes == 65536U);
    CHECK(caps.max_property_depth == 64U);
    CHECK(caps.max_name_characters == 1024U);
    CHECK(caps.max_section_entries == (1U << 24));
    CHECK(caps.max_metadata_entries == (1U << 20));
    uasset_capabilities unchanged = caps;
    CHECK(uasset_library_get_capabilities(NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_error error = {0};
    CHECK(uasset_library_get_capabilities(NULL, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.severity == UASSET_SEVERITY_ERROR);
    CHECK(error.struct_size == sizeof(error));
    uasset_error_clear(&error);
    CHECK(error.severity == UASSET_SEVERITY_INFO);
    CHECK(memcmp(&caps, &unchanged, sizeof(caps)) == 0);
}

static uint8_t* build_package(size_t* out_size) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return NULL;
    uint32_t index = 0U;
    CHECK(uasset_package_add_name(package, "Alpha", &index, NULL) == UASSET_OK);
    uasset_write_options options = {0};
    uasset_write_options_init(&options);
    uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(uasset_package_write_memory(package, &options, &bytes, &size, NULL) == UASSET_OK);
    uasset_package_release(package);
    *out_size = size;
    return bytes;
}

static void test_stream_and_raw(void) {
    size_t size = 0U;
    uint8_t* bytes = build_package(&size);
    CHECK(bytes != NULL && size > 0U);
    if (bytes == NULL)
        return;
    memory_reader reader = {bytes, size, 0U, 1U, 0};
    uasset_read_callbacks read_callbacks = {sizeof(read_callbacks), &reader, reader_read};
    uasset_package* package = uasset_package_open_stream(&read_callbacks, NULL, NULL);
    CHECK(package != NULL && reader.position == size);
    const uint8_t* original = NULL;
    size_t original_size = 0U;
    CHECK(uasset_package_get_original_bytes(package, &original, &original_size, NULL) == UASSET_OK);
    CHECK(original != NULL && original_size == size && memcmp(original, bytes, size) == 0);

    uint8_t output[4096] = {0};
    memory_writer writer = {output, 0U, sizeof(output), 0, 0U};
    uasset_write_callbacks write_callbacks = {sizeof(write_callbacks), &writer, writer_write};
    uasset_write_options write_options = {0};
    uasset_write_options_init(&write_options);
    CHECK(uasset_package_write_stream(package, &write_callbacks, &write_options, NULL) ==
          UASSET_OK);
    CHECK(writer.calls == 1U && writer.size == size && memcmp(output, bytes, size) == 0);
    uasset_package_release(package);

    writer = (memory_writer){output, 0U, sizeof(output), 1, 0U};
    CHECK(uasset_package_write_stream(NULL, &write_callbacks, &write_options, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package* created = uasset_package_create(NULL);
    CHECK(created != NULL);
    CHECK(uasset_package_write_stream(created, &write_callbacks, &write_options, NULL) ==
              UASSET_ERROR_IO &&
          writer.calls == 1U && writer.size == 0U);
    const uint8_t* empty = (const uint8_t*)1;
    size_t empty_size = 99U;
    CHECK(uasset_package_get_original_bytes(created, &empty, &empty_size, NULL) == UASSET_OK &&
          empty == NULL && empty_size == 0U);
    uasset_package_release(created);

    reader = (memory_reader){bytes, size, 0U, 7U, 1};
    CHECK(uasset_package_open_stream(&read_callbacks, NULL, NULL) == NULL);
    CHECK(uasset_package_open_stream(NULL, NULL, NULL) == NULL);
    uasset_read_callbacks missing = {sizeof(missing), NULL, NULL};
    CHECK(uasset_package_open_stream(&missing, NULL, NULL) == NULL);
    uasset_read_callbacks bad_size = {1U, &reader, reader_read};
    CHECK(uasset_package_open_stream(&bad_size, NULL, NULL) == NULL);

    const uint8_t dummy = 0U;
    uasset_package* limited = uasset_package_open_memory_with_limits(&dummy, 0U, NULL, NULL, NULL);
    CHECK(limited == NULL);
    uasset_parse_limits limits;
    memset(&limits, 0x5A, sizeof(limits));
    uasset_parse_limits_init(&limits);
    CHECK(limits.struct_size == sizeof(limits) && limits.max_string_characters > 0U);
    CHECK(limits.max_value_nodes == 65536U && limits.max_value_depth == 64U);
    uasset_parse_limits small = limits;
    small.max_name_characters = 1U;
    uasset_error error = {0};
    CHECK(uasset_package_open_memory_with_limits(bytes, size, NULL, &small, &error) == NULL);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_package* reopened =
        uasset_package_open_memory_with_limits(bytes, size, NULL, &limits, NULL);
    CHECK(reopened != NULL);
    uasset_package_release(reopened);
    uasset_parse_limits bad = limits;
    bad.struct_size = 4U;
    CHECK(uasset_package_open_memory_with_limits(bytes, size, NULL, &bad, NULL) == NULL);
    bad = limits;
    bad.reserved0 = 1U;
    CHECK(uasset_package_open_memory_with_limits(bytes, size, NULL, &bad, NULL) == NULL);
    uasset_buffer_release(bytes);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_capabilities();
    test_stream_and_raw();
    return GFailures == 0 ? 0 : 1;
}
