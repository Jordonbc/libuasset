// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

/* Current UE5.9 summary/exports from Package Summary §3 and Export Table §3.
 * Explicit locations below build non-default wire fixtures without using the
 * uncooked writer as an oracle for the fields under test. */
enum {
    EXPORTS = 3,
    DEPENDENCIES = 4,
    FIELD_BYTES = 4,
    PRELOAD_BYTES = DEPENDENCIES * FIELD_BYTES,
    HEADER_SIZE_FIELD = 44,
    BULK_OFFSET_FROM_SUMMARY_END = 40,
    COUNT_FROM_SUMMARY_END = 24,
    PRELOAD_OFFSET_FROM_SUMMARY_END = 20,
    EXPORT_BYTES = 112,
    PAYLOAD_OFFSET_IN_EXPORT = 36,
    PRELOAD_FIELDS_IN_EXPORT = 76,
};

struct dependency_range {
    int32_t first;
    int32_t counts[4];
};

struct fixture {
    uint8_t* bytes;
    size_t size;
    size_t export_start;
    size_t preload_offset;
};

static void put_le32(uint8_t* dst, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        dst[i] = (uint8_t)(value >> (i * 8));
    }
}

static void put_le64(uint8_t* dst, uint64_t value) {
    put_le32(dst, (uint32_t)value);
    put_le32(dst + 4, (uint32_t)(value >> 32));
}

static int get_section(uasset_package* package, const char* wanted, uasset_section_info* out) {
    for (uint32_t i = 0; i < uasset_package_section_count(package); ++i) {
        uasset_string name = {0};
        if (uasset_package_get_section(package, i, &name, out, NULL) != UASSET_OK) {
            return 0;
        }
        int match = name.data != NULL && strcmp(name.data, wanted) == 0;
        uasset_string_release(&name);
        if (match) {
            return out->present != 0;
        }
    }
    return 0;
}

static int make_fixture(struct fixture* out) {
    static const char* const names[EXPORTS] = {"Alpha", "Beta", "Gamma"};
    uasset_error error = {0};
    uasset_package* package = uasset_package_create(&error);
    uasset_package* seed = NULL;
    uint8_t* original = NULL;
    size_t original_size = 0;
    int ok = 0;
    if (package == NULL) {
        goto done;
    }
    int32_t class_index = 0;
    if (uasset_test_add_object_class_import(package, &class_index, &error) != UASSET_OK) {
        goto done;
    }
    for (uint32_t i = 0; i < EXPORTS; ++i) {
        uasset_export_info entry = {0};
        uint32_t name = 0;
        uint32_t unused_index = 0;
        entry.class_index = class_index;
        entry.first_export_dependency = -1;
        if (uasset_package_add_name(package, names[i], &name, &error) != UASSET_OK) {
            goto done;
        }
        entry.object_name.index = (int32_t)name;
        if (uasset_package_add_export(package, &entry, NULL, 0, &unused_index, &error) !=
            UASSET_OK) {
            goto done;
        }
    }
    if (uasset_package_write_memory(package, NULL, &original, &original_size, &error) !=
        UASSET_OK) {
        goto done;
    }
    seed = uasset_package_open_memory(original, original_size, NULL, &error);
    uasset_package_info info = {0};
    uasset_section_info summary = {0}, exports = {0};
    if (seed == NULL || uasset_package_get_info(seed, &info, &error) != UASSET_OK ||
        info.file_version_ue4 != 522 || info.file_version_ue5 != 1018 || info.byte_swapped ||
        info.has_trailer || info.total_header_size <= HEADER_SIZE_FIELD ||
        !get_section(seed, "summary", &summary) || !get_section(seed, "export table", &exports) ||
        summary.end_offset < BULK_OFFSET_FROM_SUMMARY_END ||
        summary.end_offset > (uint64_t)info.total_header_size ||
        exports.end_offset < exports.offset ||
        exports.end_offset - exports.offset != EXPORTS * EXPORT_BYTES ||
        exports.end_offset > (uint64_t)info.total_header_size ||
        original_size != (size_t)info.total_header_size + FIELD_BYTES) {
        fprintf(stderr, "Synthetic seed no longer matches current package layout\n");
        goto done;
    }
    size_t header = (size_t)info.total_header_size;
    uint32_t amended_header = (uint32_t)(header + PRELOAD_BYTES);
    size_t summary_end = (size_t)summary.end_offset;
    out->bytes = (uint8_t*)malloc(original_size + PRELOAD_BYTES);
    if (out->bytes == NULL) {
        goto done;
    }
    out->size = original_size + PRELOAD_BYTES;
    out->export_start = (size_t)exports.offset;
    out->preload_offset = header;
    memcpy(out->bytes, original, header);
    memcpy(out->bytes + amended_header, original + header, FIELD_BYTES);
    put_le32(out->bytes + HEADER_SIZE_FIELD, amended_header);
    put_le64(out->bytes + summary_end - BULK_OFFSET_FROM_SUMMARY_END,
             info.bulk_data_start_offset == 0 ? 0U : amended_header);
    put_le32(out->bytes + summary_end - COUNT_FROM_SUMMARY_END, DEPENDENCIES);
    put_le32(out->bytes + summary_end - PRELOAD_OFFSET_FROM_SUMMARY_END, (uint32_t)header);
    for (size_t i = 0; i < EXPORTS; ++i) {
        put_le64(out->bytes + out->export_start + i * EXPORT_BYTES + PAYLOAD_OFFSET_IN_EXPORT,
                 amended_header);
    }
    /* Equal package index values in distinct array slots are valid. */
    for (size_t i = 0; i < DEPENDENCIES; ++i) {
        put_le32(out->bytes + header + i * FIELD_BYTES, 1);
    }
    ok = 1;
done:
    if (!ok) {
        fprintf(stderr, "Could not author preload fixture: %s\n", error.message);
    }
    uasset_package_release(seed);
    uasset_package_release(package);
    uasset_buffer_release(original);
    return ok;
}

static int check_contents(uasset_package* package,
                          const struct dependency_range expected[EXPORTS]) {
    if (uasset_package_preload_dependency_count(package) != DEPENDENCIES) {
        return 0;
    }
    for (uint32_t i = 0; i < DEPENDENCIES; ++i) {
        int32_t value = 0;
        if (uasset_package_get_preload_dependency(package, i, &value, NULL) != UASSET_OK ||
            value != 1) {
            return 0;
        }
    }
    for (uint32_t i = 0; i < EXPORTS; ++i) {
        uasset_export_info entry = {0};
        if (uasset_package_get_export(package, i, &entry, NULL) != UASSET_OK ||
            entry.first_export_dependency != expected[i].first ||
            entry.serialization_before_serialization_dependencies != expected[i].counts[0] ||
            entry.create_before_serialization_dependencies != expected[i].counts[1] ||
            entry.serialization_before_create_dependencies != expected[i].counts[2] ||
            entry.create_before_create_dependencies != expected[i].counts[3]) {
            return 0;
        }
    }
    return 1;
}

static int verify_round_trip(uasset_package* package,
                             const struct dependency_range expected[EXPORTS], uasset_error* error) {
    uint8_t *serialized = NULL, *second = NULL;
    size_t size = 0, second_size = 0;
    uasset_package* reopened = NULL;
    uasset_open_options verify;
    uasset_open_options_init(&verify);
    verify.verify_saved_hash = 1;
    int ok =
        check_contents(package, expected) &&
        uasset_package_write_memory(package, NULL, &serialized, &size, error) == UASSET_OK &&
        (reopened = uasset_package_open_memory(serialized, size, &verify, error)) != NULL &&
        check_contents(reopened, expected) &&
        uasset_package_write_memory(reopened, NULL, &second, &second_size, error) == UASSET_OK &&
        size == second_size && memcmp(serialized, second, size) == 0;
    uasset_package_release(reopened);
    uasset_buffer_release(serialized);
    uasset_buffer_release(second);
    return ok;
}

/** Writes the same raw package index into every flat preload array slot. */
static void set_preload_values(struct fixture* f, int32_t value) {
    for (size_t i = 0; i < DEPENDENCIES; ++i) {
        put_le32(f->bytes + f->preload_offset + i * FIELD_BYTES, (uint32_t)value);
    }
}

/** Verifies whether a flat preload package index is accepted or rejected. */
static int run_preload_value_case(struct fixture* f, int32_t value, int accepted) {
    set_preload_values(f, value);
    uasset_error error = {0};
    uasset_open_options options;
    uasset_open_options_init(&options);
    uasset_package* package = uasset_package_open_memory(f->bytes, f->size, &options, &error);
    int ok = accepted ? package != NULL
                      : package == NULL && error.code == UASSET_ERROR_MALFORMED_STRUCTURE &&
                            strcmp(error.section, "preload dependency") == 0 &&
                            strstr(error.message, "out of range") != NULL;
    if (!ok) {
        fprintf(stderr, "preload value=%d: package=%s code=%d section=%s error=%s\n", (int)value,
                package == NULL ? "rejected" : "accepted", (int)error.code, error.section,
                error.message);
    }
    uasset_package_release(package);
    set_preload_values(f, 1);
    return ok;
}

static int run_case(struct fixture* f, const char* name,
                    const struct dependency_range ranges[EXPORTS], const char* expected_error) {
    for (size_t i = 0; i < EXPORTS; ++i) {
        uint8_t* fields = f->bytes + f->export_start + i * EXPORT_BYTES + PRELOAD_FIELDS_IN_EXPORT;
        put_le32(fields, (uint32_t)ranges[i].first);
        for (size_t j = 0; j < 4; ++j) {
            put_le32(fields + (j + 1) * FIELD_BYTES, (uint32_t)ranges[i].counts[j]);
        }
    }
    /* The seed's digest predates the edits. Verify structure here and require
     * a verified new digest once a valid fixture is reserialized. */
    uasset_open_options unchecked_seed;
    uasset_open_options_init(&unchecked_seed);
    unchecked_seed.verify_saved_hash = 0;
    uasset_error error = {0};
    uasset_package* read = uasset_package_open_memory(f->bytes, f->size, &unchecked_seed, &error);
    int ok = expected_error == NULL
                 ? read != NULL && verify_round_trip(read, ranges, &error)
                 : read == NULL && error.code == UASSET_ERROR_MALFORMED_STRUCTURE &&
                       strcmp(error.section, "export-table") == 0 &&
                       strstr(error.message, expected_error) != NULL;
    if (!ok) {
        fprintf(stderr, "%s: package=%s code=%d section=%s error=%s\n", name,
                read == NULL ? "rejected" : "accepted", (int)error.code, error.section,
                error.message);
    }
    uasset_package_release(read);
    return ok;
}

int main(void) {
    static const struct {
        const char* name;
        struct dependency_range ranges[EXPORTS];
        const char* error;
    } cases[] = {
        {"unordered adjacent blocks and terminal empty range",
         {{2, {1, 0, 0, 1}}, {0, {0, 2, 0, 0}}, {4, {0, 0, 0, 0}}},
         NULL},
        {"empty range shares occupied start; unclaimed slots are allowed",
         {{1, {0, 0, 0, 0}}, {1, {0, 0, 1, 0}}, {-1, {0, 0, 0, 0}}},
         NULL},
        {"identical starts and duplicate slot ownership",
         {{1, {1, 0, 0, 0}}, {1, {0, 0, 0, 1}}, {-1, {0, 0, 0, 0}}},
         "overlap"},
        {"partial overlap crosses category boundary",
         {{0, {1, 1, 0, 0}}, {1, {0, 0, 2, 0}}, {-1, {0, 0, 0, 0}}},
         "overlap"},
        {"contained and unordered",
         {{1, {0, 0, 0, 1}}, {0, {4, 0, 0, 0}}, {-1, {0, 0, 0, 0}}},
         "overlap"},
        {"overlap after disjoint interval",
         {{0, {1, 0, 0, 0}}, {2, {1, 0, 1, 0}}, {3, {1, 0, 0, 0}}},
         "overlap"},
        {"in-bounds start, out-of-bounds end",
         {{4, {1, 0, 0, 0}}, {-1, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}},
         "exceeds"},
        {"sum of category counts exceeds int32",
         {{0, {INT32_MAX, INT32_MAX, 0, 0}}, {-1, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}},
         "exceeds"},
        {"negative category count",
         {{0, {-1, 0, 0, 0}}, {-1, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}},
         "negative"},
        {"absent start with a nonempty category",
         {{-1, {0, 1, 0, 0}}, {-1, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}},
         "nonzero"},
        {"negative start below absent sentinel",
         {{-2, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}},
         "negative"},
        {"start beyond preload array with empty categories",
         {{5, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}},
         "exceeds"},
        {"terminal start with nonempty category",
         {{4, {1, 0, 0, 0}}, {-1, {0, 0, 0, 0}}, {-1, {0, 0, 0, 0}}},
         "exceeds"},
    };
    struct fixture f = {0};
    int ok = make_fixture(&f);
    if (ok) {
        static const struct {
            int32_t value;
            int accepted;
        } value_cases[] = {
            {1, 1}, {3, 1}, {-1, 1}, {-2, 1}, {4, 0}, {-3, 0}, {INT32_MIN, 0}, {INT32_MAX, 0},
        };
        for (size_t i = 0; i < sizeof(value_cases) / sizeof(value_cases[0]); ++i) {
            if (!run_preload_value_case(&f, value_cases[i].value, value_cases[i].accepted)) {
                ok = 0;
            }
        }
    }
    if (ok) {
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            if (!run_case(&f, cases[i].name, cases[i].ranges, cases[i].error)) {
                ok = 0;
            }
        }
    }
    free(f.bytes);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
