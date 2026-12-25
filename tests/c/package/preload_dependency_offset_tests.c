#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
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

enum {
    kSummaryFieldSize = 4,
    kPreloadCountFromSummaryEnd = 24,
    kPreloadOffsetFromSummaryEnd = 20,
    kBitsPerByte = 8,
    kByteMask = 0xFF
};

struct preload_offset_case {
    int32_t count;
    int32_t offset;
    int accepted;
};

static void store_i32_le(uint8_t* out, int32_t value) {
    const uint32_t raw = (uint32_t)value;
    for (unsigned int index = 0; index < kSummaryFieldSize; ++index) {
        out[index] = (uint8_t)((raw >> (kBitsPerByte * index)) & kByteMask);
    }
}

static int32_t load_i32_le(const uint8_t* data) {
    uint32_t raw = 0;
    for (unsigned int index = 0; index < kSummaryFieldSize; ++index) {
        raw |= ((uint32_t)data[index]) << (kBitsPerByte * index);
    }
    return (int32_t)raw;
}

static int find_summary_end(lu_package* package, uint64_t* out_end) {
    for (uint32_t index = 0; index < lu_package_section_count(package); ++index) {
        lu_string name = {0};
        lu_section_info info = {0};
        if (lu_package_get_section(package, index, &name, &info, NULL) != LU_OK) {
            lu_string_release(&name);
            return 0;
        }
        const int is_summary = name.data != NULL && strcmp(name.data, "summary") == 0;
        lu_string_release(&name);
        if (is_summary) {
            *out_end = info.end_offset;
            return 1;
        }
    }
    return 0;
}

static int preload_section_present(lu_package* package) {
    for (uint32_t index = 0; index < lu_package_section_count(package); ++index) {
        lu_string name = {0};
        lu_section_info info = {0};
        if (lu_package_get_section(package, index, &name, &info, NULL) != LU_OK) {
            lu_string_release(&name);
            return 0;
        }
        const int is_preload = name.data != NULL && strcmp(name.data, "preload dependencies") == 0;
        lu_string_release(&name);
        if (is_preload) {
            return info.present != 0;
        }
    }
    return 0;
}

static int build_seed(uint8_t** out_bytes, size_t* out_size, uint64_t* out_summary_end) {
    lu_error error = {0};
    lu_package* package = lu_package_create(&error);
    if (package == NULL) {
        return 0;
    }
    uint32_t name_index = 0;
    uint32_t export_index = 0;
    if (lu_package_add_name(package, "Asset", &name_index, &error) != LU_OK) {
        lu_package_release(package);
        return 0;
    }
    int32_t class_index = 0;
    if (lu_test_add_object_class_import(package, &class_index, &error) != LU_OK) {
        lu_package_release(package);
        return 0;
    }
    lu_export_info export_info = {0};
    export_info.class_index = class_index;
    export_info.object_name.index = (int32_t)name_index;
    export_info.first_export_dependency = -1;
    const int added =
        lu_package_add_export(package, &export_info, NULL, 0, &export_index, &error) == LU_OK;
    if (!added) {
        lu_package_release(package);
        return 0;
    }
    if (lu_package_write_memory(package, NULL, out_bytes, out_size, &error) != LU_OK) {
        lu_package_release(package);
        return 0;
    }
    lu_package_release(package);

    lu_error open_error = {0};
    lu_package* loaded = lu_package_open_memory(*out_bytes, *out_size, NULL, &open_error);
    if (loaded == NULL || !find_summary_end(loaded, out_summary_end)) {
        lu_package_release(loaded);
        lu_buffer_release(*out_bytes);
        *out_bytes = NULL;
        *out_size = 0;
        return 0;
    }
    lu_package_release(loaded);
    return 1;
}

static int run_case(const uint8_t* seed, size_t seed_size, uint64_t summary_end,
                    const struct preload_offset_case* test_case) {
    uint8_t* bytes = (uint8_t*)malloc(seed_size);
    if (bytes == NULL) {
        return 0;
    }
    memcpy(bytes, seed, seed_size);
    const size_t count_offset = (size_t)(summary_end - kPreloadCountFromSummaryEnd);
    const size_t offset_field = (size_t)(summary_end - kPreloadOffsetFromSummaryEnd);
    store_i32_le(bytes + count_offset, test_case->count);
    store_i32_le(bytes + offset_field, test_case->offset);

    lu_error error = {0};
    lu_package* package = lu_package_open_memory(bytes, seed_size, NULL, &error);
    int ok = 0;
    if (test_case->accepted) {
        ok = package != NULL;
        if (ok) {
            lu_package_details details = {0};
            ok = lu_package_get_details(package, &details, &error) == LU_OK &&
                 details.preload_dependency_count == test_case->count &&
                 details.preload_dependency_loaded_count == 0U &&
                 lu_package_preload_dependency_count(package) == 0U &&
                 !preload_section_present(package);
        }
        if (ok) {
            uint8_t* written = NULL;
            size_t written_size = 0;
            lu_error write_error = {0};
            ok = lu_package_write_memory(package, NULL, &written, &written_size, &write_error) ==
                     LU_OK &&
                 written_size == seed_size &&
                 load_i32_le(written + offset_field) == test_case->offset;
            if (ok) {
                lu_open_options verify;
                lu_open_options_init(&verify);
                verify.verify_saved_hash = 1;
                lu_package* reopened =
                    lu_package_open_memory(written, written_size, &verify, &write_error);
                lu_package_details reopened_details = {0};
                ok = reopened != NULL &&
                     lu_package_get_details(reopened, &reopened_details, &write_error) == LU_OK &&
                     reopened_details.preload_dependency_count == test_case->count &&
                     reopened_details.preload_dependency_loaded_count == 0U &&
                     lu_package_preload_dependency_count(reopened) == 0U;
                lu_package_release(reopened);
            }
            lu_buffer_release(written);
        }
    } else {
        ok = package == NULL && error.code == LU_ERROR_MALFORMED_STRUCTURE &&
             strstr(error.section, "PreloadDependencyOffset") != NULL;
    }
    if (!ok) {
        fprintf(stderr, "count=%d offset=%d accepted=%d package=%s code=%d section=%s msg=%s\n",
                (int)test_case->count, (int)test_case->offset, test_case->accepted,
                package == NULL ? "rejected" : "accepted", (int)error.code, error.section,
                error.message);
    }
    lu_package_release(package);
    free(bytes);
    return ok;
}

int main(void) {
    uint8_t* seed = NULL;
    size_t seed_size = 0;
    uint64_t summary_end = 0;
    REQUIRE(build_seed(&seed, &seed_size, &summary_end));
    if (seed == NULL) {
        return 1;
    }
    static const struct preload_offset_case cases[] = {
        {-1, -1, 1},     {-1, INT32_MIN, 1}, {-1, INT32_MAX, 1}, {0, -1234567, 1},
        {0, 1234567, 1}, {1, -1, 0},         {1, INT32_MAX, 0},
    };
    int ok = 1;
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        if (!run_case(seed, seed_size, summary_end, &cases[index])) {
            ok = 0;
        }
    }
    lu_buffer_release(seed);
    return ok ? 0 : 1;
}
