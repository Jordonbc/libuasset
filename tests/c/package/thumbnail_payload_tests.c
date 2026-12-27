// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/thumbnail.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Deliberately opaque synthetic bytes, not a real image or a package fixture on disk. */
static const uint8_t GPayload[] = {1U, 2U, 3U, 4U};
enum { WIRE_I32_SIZE = 4, THUMBNAIL_HEADER_SIZE = 3 * WIRE_I32_SIZE };

#define REQUIRE(condition)                                                                         \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "thumbnail consumer line %d: %s\n", __LINE__, #condition);             \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

/** Check the public payload and metadata agree, including ownership of strings vs bytes. */
static int check_entry(uasset_package* package, int jpeg, size_t expected_size, uint64_t* offset) {
    const uint8_t* data = GPayload;
    size_t size = SIZE_MAX;
    uasset_thumbnail_info info = {0};
    uasset_string object_class = {0}, path = {0};
    uasset_error error = {0};
    REQUIRE(uasset_package_thumbnail_count(package) == 1);
    REQUIRE(uasset_package_get_thumbnail(package, 0, &info, &object_class, &path, &error) ==
            UASSET_OK);
    REQUIRE(strcmp(object_class.data, "Blueprint") == 0 && strcmp(path.data, "TestAsset") == 0);
    uasset_string_release(&object_class);
    uasset_string_release(&path);
    REQUIRE(info.is_jpeg == jpeg && info.compressed_size == expected_size);
    REQUIRE(uasset_package_get_thumbnail_payload(package, 0, &data, &size, &error) == UASSET_OK);
    REQUIRE(error.code == UASSET_OK && size == expected_size);
    if (size == 0) {
        REQUIRE(data == NULL);
    } else {
        REQUIRE(data != NULL && memcmp(data, GPayload, size) == 0);
    }
    if (offset != NULL) {
        *offset = info.payload_offset;
    }
    return 0;
}

/** Invalid outputs and absent entries must not leave a stale borrowed view. */
static int check_errors(uasset_package* empty) {
    const uint8_t* data = GPayload;
    size_t size = SIZE_MAX;
    uasset_error error = {0};
    REQUIRE(uasset_package_thumbnail_count(empty) == 0);
    REQUIRE(uasset_package_get_thumbnail_payload(empty, 0, &data, &size, &error) ==
            UASSET_ERROR_INVALID_ARGUMENT);
    REQUIRE(error.code == UASSET_ERROR_INVALID_ARGUMENT &&
            strcmp(error.section, "thumbnails") == 0);
    REQUIRE(data == NULL && size == 0);
    data = GPayload;
    REQUIRE(uasset_package_get_thumbnail_payload(empty, 0, &data, NULL, NULL) ==
                UASSET_ERROR_INVALID_ARGUMENT &&
            data == NULL);
    size = SIZE_MAX;
    REQUIRE(uasset_package_get_thumbnail_payload(empty, 0, NULL, &size, NULL) ==
                UASSET_ERROR_INVALID_ARGUMENT &&
            size == 0);
    data = GPayload;
    size = SIZE_MAX;
    REQUIRE(uasset_package_get_thumbnail_payload(NULL, 0, &data, &size, NULL) ==
                UASSET_ERROR_INVALID_ARGUMENT &&
            data == NULL && size == 0);
    return 0;
}

/** Exercise a true C consumer with an independently generated metadata-rich input. */
int main(int argc, char** argv) {
    const char* path = getenv("LIBUASSET_THUMBNAIL_FIXTURE");
    if (path == NULL && argc == 2) {
        path = argv[1]; /* Also permit running against an installed library. */
    }
    REQUIRE(path != NULL);
    uasset_error error = {0};
    uasset_package* empty = uasset_package_create(&error);
    REQUIRE(empty != NULL && check_errors(empty) == 0);
    uasset_package_release(empty);

    uasset_package* original = uasset_package_open_file(path, NULL, &error);
    REQUIRE(original != NULL);
    uint64_t payload_offset = 0;
    REQUIRE(check_entry(original, 1, sizeof(GPayload), &payload_offset) == 0);
    const uint8_t* stale = GPayload;
    size_t count = SIZE_MAX;
    REQUIRE(uasset_package_get_thumbnail_payload(original, UINT32_MAX, &stale, &count, &error) ==
                UASSET_ERROR_INVALID_ARGUMENT &&
            stale == NULL && count == 0);

    uint8_t* wire = NULL;
    size_t wire_size = 0;
    REQUIRE(uasset_package_write_memory(original, NULL, &wire, &wire_size, &error) == UASSET_OK);
    uasset_package_release(original);
    uasset_package* reopened = uasset_package_open_memory(wire, wire_size, NULL, &error);
    REQUIRE(reopened != NULL && check_entry(reopened, 1, sizeof(GPayload), &payload_offset) == 0);
    uasset_package_release(reopened);

    /* Branch from the synthetic wire input, without relying on a media decoder.
       Width/height/count are little-endian int32 fields immediately before the bytes. */
    REQUIRE(payload_offset <= wire_size &&
            THUMBNAIL_HEADER_SIZE + sizeof(GPayload) <= wire_size - (size_t)payload_offset);
    uint8_t* header = wire + (size_t)payload_offset;
    memset(header + WIRE_I32_SIZE, 0, WIRE_I32_SIZE);
    header[WIRE_I32_SIZE] = 32; /* Positive height denotes PNG on the wire. */
    uasset_package* png = uasset_package_open_memory(wire, wire_size, NULL, &error);
    REQUIRE(png != NULL && check_entry(png, 0, sizeof(GPayload), NULL) == 0);
    memset(header, 0, THUMBNAIL_HEADER_SIZE); /* Present entry: no image data. */
    uasset_package* blank = uasset_package_open_memory(wire, wire_size, NULL, &error);
    uasset_buffer_release(wire);
    REQUIRE(blank != NULL && check_entry(blank, 0, 0, NULL) == 0);
    /* Borrowed package storage is independent of the already released input buffer. */
    REQUIRE(check_entry(png, 0, sizeof(GPayload), NULL) == 0);
    uasset_package_release(blank);
    uasset_package_release(png);
    return 0;
}
