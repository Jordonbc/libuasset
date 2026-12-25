#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/stream.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

#define REQUIRE(x)                                                                                 \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #x);                                             \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static int build_and_map(const char* path) {
    lu_error error;
    lu_package* package = lu_package_create(&error);
    REQUIRE(package != NULL);
    uint32_t index = 0;
    REQUIRE(lu_package_add_name(package, "MappedAsset", &index, &error) == LU_OK);
    const size_t payload_size = 64U * 1024U;
    uint8_t* payload = (uint8_t*)malloc(payload_size);
    REQUIRE(payload != NULL);
    for (size_t i = 0; i < payload_size; ++i) {
        payload[i] = (uint8_t)((i * 17U + 3U) & 0xFFU);
    }
    lu_export_info info;
    memset(&info, 0, sizeof info);
    int32_t class_index = 0;
    REQUIRE(lu_test_add_object_class_import(package, &class_index, &error) == LU_OK);
    info.class_index = class_index;
    info.object_name.index = (int32_t)index;
    info.first_export_dependency = -1;
    REQUIRE(lu_package_add_export(package, &info, payload, payload_size, &index, &error) == LU_OK);
    free(payload);
    REQUIRE(lu_package_write_file(package, path, NULL, &error) == LU_OK);
    lu_package_release(package);

    lu_open_options options;
    lu_open_options_init(&options);
    options.verify_saved_hash = 1U;
    lu_package* mapped = lu_package_open_file_mapped(path, &options, &error);
    REQUIRE(mapped != NULL);
    REQUIRE(lu_package_is_memory_mapped(mapped) == 1U);
    const uint8_t* original = NULL;
    size_t original_size = 0;
    REQUIRE(lu_package_get_original_bytes(mapped, &original, &original_size, &error) == LU_OK);
    REQUIRE(original != NULL && original_size > payload_size);
    const uint8_t* borrowed = NULL;
    size_t borrowed_size = 0;
    REQUIRE(lu_package_get_export_payload(mapped, 0U, &borrowed, &borrowed_size, &error) == LU_OK);
    REQUIRE(borrowed != NULL && borrowed_size == payload_size);
    REQUIRE(borrowed >= original && borrowed < original + original_size);
    for (size_t i = 0; i < payload_size; i += 1021U) {
        REQUIRE(borrowed[i] == (uint8_t)((i * 17U + 3U) & 0xFFU));
    }
    uint8_t* rewritten = NULL;
    size_t rewritten_size = 0;
    REQUIRE(lu_package_write_memory(mapped, NULL, &rewritten, &rewritten_size, &error) == LU_OK);
    REQUIRE(rewritten != NULL && rewritten_size == original_size);
    REQUIRE(memcmp(rewritten, original, original_size) == 0);
    lu_buffer_release(rewritten);
    lu_package_release(mapped);

    lu_package* regular = lu_package_open_file(path, NULL, &error);
    REQUIRE(regular != NULL);
    REQUIRE(lu_package_is_memory_mapped(regular) == 0U);
    lu_package_release(regular);
    REQUIRE(lu_package_is_memory_mapped(NULL) == 0U);
    return 0;
}

int main(int argc, char** argv) {
    const char* base = argc > 1 ? argv[1] : "mapped_file_open_test";
    char path[1024];
    if (snprintf(path, sizeof path, "%s.mapped.uasset", base) >= (int)sizeof path) {
        return 1;
    }
    if (build_and_map(path) != 0) {
        return 1;
    }
    remove(path);

    lu_error error;
    REQUIRE(lu_package_open_file_mapped(path, NULL, &error) == NULL);
    REQUIRE(error.code == LU_ERROR_IO);
    REQUIRE(lu_package_open_file_mapped(NULL, NULL, &error) == NULL);
    REQUIRE(error.code == LU_ERROR_INVALID_ARGUMENT);
    char text_path[1024];
    REQUIRE(snprintf(text_path, sizeof text_path, "%s.utxt", base) < (int)sizeof text_path);
    REQUIRE(lu_package_open_file_mapped(text_path, NULL, &error) == NULL);
    REQUIRE(error.code == LU_ERROR_UNSUPPORTED_TEXT_FORMAT);
    printf("[PASS] integration.c.mapped_file_open\n");
    return 0;
}
