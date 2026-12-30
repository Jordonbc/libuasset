// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_authoring.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/references.h>
#include <libuasset/advanced/package/transaction.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_EXPORT_A,
    N_ASSET,
    N_HEALTH,
    N_INT_PROPERTY,
    N_COUNT
};

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void put_u32(uint8_t* out, size_t* pos, uint32_t value) {
    unsigned i = 0U;
    for (; i < 4U; ++i) {
        out[(*pos)++] = (uint8_t)((value >> (8U * i)) & 0xFFU);
    }
}

static void put_name(uint8_t* out, size_t* pos, uint32_t index) {
    put_u32(out, pos, index);
    put_u32(out, pos, 0U);
}

static size_t build_script(uint8_t* script, uint32_t health_name, uint32_t int_prop,
                           int32_t value) {
    size_t pos = 0U;
    script[pos++] = 0U;
    put_name(script, &pos, health_name);
    put_name(script, &pos, int_prop);
    put_u32(script, &pos, 0U);
    put_u32(script, &pos, 4U);
    script[pos++] = 0U;
    put_u32(script, &pos, (uint32_t)value);
    put_name(script, &pos, N_NONE);
    return pos;
}

static size_t build_payload(uint8_t* payload, uint32_t health_name, uint32_t int_prop,
                            int32_t value, size_t* out_script_size) {
    const size_t script_size = build_script(payload, health_name, int_prop, value);
    size_t pos = script_size;
    put_u32(payload, &pos, 0U);
    *out_script_size = script_size;
    return pos;
}

static uasset_package* make_package(int with_export) {
    static const char* const names[N_COUNT] = {
        "None",   "/Script/CoreUObject", "Package", "Class", "Object", "ExportA", "Asset",
        "Health", "IntProperty"};
    uasset_package* package = uasset_package_create(NULL);
    uint32_t indices[N_COUNT];
    if (package == NULL) {
        return NULL;
    }
    for (uint32_t i = 0U; i < (uint32_t)N_COUNT; ++i) {
        if (uasset_package_add_name(package, names[i], &indices[i], NULL) != UASSET_OK) {
            uasset_package_release(package);
            return NULL;
        }
    }
    uasset_import_info import;
    memset(&import, 0, sizeof(import));
    import.class_package.index = (int32_t)indices[N_CORE];
    import.class_name.index = (int32_t)indices[N_PACKAGE];
    import.object_name.index = (int32_t)indices[N_CORE];
    {
        uasset_error error;
        memset(&error, 0, sizeof(error));
        uint32_t out_index = 0U;
        if (uasset_package_add_import(package, &import, &out_index, &error) != UASSET_OK) {
            fprintf(stderr, "import0: %s\n", error.message);
            uasset_package_release(package);
            return NULL;
        }
        import.class_name.index = (int32_t)indices[N_CLASS];
        import.object_name.index = (int32_t)indices[N_OBJECT];
        import.outer_index = -1;
        if (uasset_package_add_import(package, &import, &out_index, &error) != UASSET_OK) {
            fprintf(stderr, "import1: %s\n", error.message);
            uasset_package_release(package);
            return NULL;
        }
    }
    if (with_export) {
        uint8_t payload[256] = {0};
        size_t script_size = 0U;
        size_t size =
            build_payload(payload, indices[N_HEALTH], indices[N_INT_PROPERTY], 7, &script_size);
        uasset_export_info info;
        memset(&info, 0, sizeof(info));
        info.class_index = -2;
        info.first_export_dependency = -1;
        info.object_name.index = (int32_t)indices[N_EXPORT_A];
        info.script_serialization_start_offset = 0;
        info.script_serialization_end_offset = (int64_t)script_size;
        uint32_t out_export = 0U;
        if (uasset_package_add_export(package, &info, payload, size, &out_export, NULL) !=
            UASSET_OK) {
            uasset_package_release(package);
            return NULL;
        }
    }
    return package;
}

static void test_transaction_commit_and_reopen(void) {
    uasset_package* package = make_package(0);
    uasset_package_transaction* transaction = NULL;
    uasset_package_transaction* nested = NULL;
    uasset_package* borrowed = NULL;
    uint8_t* bytes = NULL;
    size_t size = 0U;
    uint32_t name_index = 0U;
    uint32_t import_index = 0U;
    uint32_t export_index = 0U;
    uasset_error error;
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    CHECK(uasset_package_transaction_begin(package, &transaction, &error) == UASSET_OK);
    CHECK(package != NULL && transaction != NULL);
    CHECK(uasset_package_transaction_begin(package, &nested, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    borrowed = uasset_package_transaction_package(transaction);
    CHECK(borrowed != NULL && uasset_package_export_count(borrowed) == 0U);
    CHECK(uasset_package_transaction_add_name(transaction, "ExportA", &name_index, &error) ==
          UASSET_OK);
    CHECK(uasset_package_transaction_add_or_reuse_import(
              transaction,
              &(uasset_import_info){{(int32_t)N_CORE, 0},
                                    {(int32_t)N_PACKAGE, 0},
                                    0,
                                    {(int32_t)N_CORE, 0},
                                    {0, 0},
                                    0U,
                                    0U,
                                    {0, 0}},
              &import_index, &error) == UASSET_OK);
    CHECK(import_index == 0U);
    {
        uint8_t payload[256] = {0};
        size_t script_size = 0U;
        const size_t payload_size =
            build_payload(payload, N_HEALTH, N_INT_PROPERTY, 11, &script_size);
        const uasset_import_info object_import = {{(int32_t)N_CORE, 0},
                                                  {(int32_t)N_CLASS, 0},
                                                  -1,
                                                  {(int32_t)N_OBJECT, 0},
                                                  {0, 0},
                                                  0U,
                                                  0U,
                                                  {0, 0}};
        CHECK(uasset_package_transaction_add_or_reuse_import(transaction, &object_import,
                                                             &import_index, &error) == UASSET_OK);
        CHECK(import_index == 1U);
        uasset_export_info info;
        memset(&info, 0, sizeof(info));
        info.class_index = -2;
        info.first_export_dependency = -1;
        info.object_name.index = (int32_t)name_index;
        info.script_serialization_end_offset = (int64_t)script_size;
        CHECK(uasset_package_transaction_add_export(transaction, &info, payload, payload_size,
                                                    &export_index, &error) == UASSET_OK);
        CHECK(export_index == 0U);
    }
    CHECK(uasset_package_transaction_validate(transaction, &error) == UASSET_OK);
    CHECK(uasset_package_transaction_set_package_flags(transaction, 0x10000U, &error) == UASSET_OK);
    CHECK(uasset_package_transaction_commit(transaction, NULL, &bytes, &size, &error) == UASSET_OK);
    CHECK(bytes != NULL && size > 0U);
    CHECK(uasset_package_transaction_package(transaction) == NULL);
    uasset_package_transaction_release(transaction);
    {
        uasset_package* reopened = uasset_package_open_memory(bytes, size, NULL, &error);
        CHECK(reopened != NULL);
        if (reopened != NULL) {
            CHECK(uasset_package_export_count(reopened) == 1U);
            CHECK(uasset_package_import_count(reopened) == 2U);
            uasset_package_release(reopened);
        }
    }
    uasset_buffer_release(bytes);
    uasset_package_release(package);
}

static void test_transaction_rollback_and_failure(void) {
    uasset_package* package = make_package(1);
    uasset_package_transaction* transaction = NULL;
    uasset_error error;
    uint32_t ignored = 0U;
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    CHECK(uasset_package_transaction_begin(package, &transaction, &error) == UASSET_OK);
    CHECK(uasset_package_transaction_add_name(transaction, "TempName", &ignored, &error) ==
          UASSET_OK);
    CHECK(uasset_package_transaction_package(transaction) != NULL);
    uasset_package_transaction_rollback(transaction);
    CHECK(uasset_package_transaction_package(transaction) == NULL);
    CHECK(uasset_package_name_count(package) == (uint32_t)N_COUNT);
    CHECK(uasset_package_transaction_add_name(transaction, "AfterClose", &ignored, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_package_transaction_release(transaction);

    CHECK(uasset_package_transaction_begin(package, &transaction, &error) == UASSET_OK);
    CHECK(uasset_package_transaction_remove_export(transaction, 99U, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    {
        uint8_t sentinel = 0xAAU;
        uint8_t* out_data = &sentinel;
        size_t out_size = 123U;
        CHECK(uasset_package_transaction_set_export_payload(
                  transaction, 99U, NULL, 0U, 0, 0, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_transaction_commit(transaction, NULL, &out_data, &out_size, &error) ==
              UASSET_OK);
        CHECK(out_data != &sentinel && out_size > 0U);
        uasset_buffer_release(out_data);
    }
    uasset_package_transaction_release(transaction);
    uasset_package_release(package);
}

static void test_modify_duplicate_remove(void) {
    uasset_package* package = make_package(1);
    uasset_package_transaction* transaction = NULL;
    uasset_error error;
    uint32_t duplicate_index = 0U;
    uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    CHECK(uasset_package_transaction_begin(package, &transaction, &error) == UASSET_OK);
    {
        uasset_transaction_duplicate_options options;
        memset(&options, 0, sizeof(options));
        options.struct_size = sizeof(options);
        options.flags = UASSET_TRANSACTION_DUPLICATE_HAS_OBJECT_NAME;
        options.object_name_text = "ExportB";
        CHECK(uasset_package_transaction_duplicate_export(transaction, 0U, &options,
                                                          &duplicate_index, &error) == UASSET_OK);
        CHECK(duplicate_index == 1U);
    }
    {
        uasset_transaction_export_patch patch;
        memset(&patch, 0, sizeof(patch));
        patch.struct_size = sizeof(patch);
        patch.field_flags =
            UASSET_TRANSACTION_PATCH_OBJECT_FLAGS | UASSET_TRANSACTION_PATCH_FORCED_EXPORT;
        patch.object_flags = 0x00000010U;
        patch.forced_export = 1U;
        CHECK(uasset_package_transaction_modify_export(transaction, 1U, &patch, &error) ==
              UASSET_OK);
    }
    {
        uasset_transaction_remove_export_options options;
        memset(&options, 0, sizeof(options));
        options.struct_size = sizeof(options);
        options.flags = UASSET_TRANSACTION_REMOVE_HAS_REPLACEMENT;
        options.replacement_export_index = 0U;
        CHECK(uasset_package_transaction_remove_export(transaction, 1U, &options, &error) ==
              UASSET_OK);
    }
    CHECK(uasset_package_transaction_refresh_dependencies(transaction, &error) == UASSET_OK);
    CHECK(uasset_package_transaction_commit(transaction, NULL, &bytes, &size, &error) == UASSET_OK);
    if (bytes != NULL) {
        uasset_package* reopened = uasset_package_open_memory(bytes, size, NULL, &error);
        CHECK(reopened != NULL && uasset_package_export_count(reopened) == 1U);
        if (reopened != NULL) {
            uasset_package_release(reopened);
        }
    }
    uasset_buffer_release(bytes);
    uasset_package_transaction_release(transaction);
    uasset_package_release(package);
}

static void test_payload_authoring_and_references(void) {
    uasset_package* package = make_package(1);
    uasset_error error;
    uint8_t script[128] = {0};
    const size_t script_size = build_script(script, N_HEALTH, N_INT_PROPERTY, 5);
    uint8_t* data = NULL;
    size_t size = 0U;
    uasset_package_reference_coverage_info coverage;
    uasset_package_reference_maps maps;
    uint8_t sentinel = 0x55U;
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_object_payload_authoring_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.script = script;
    desc.script_size = script_size;
    CHECK(uasset_package_author_object_payload(package, &desc, &data, &size, &error) == UASSET_OK);
    CHECK(data != NULL && size == script_size + 4U);
    uasset_buffer_release(data);
    data = NULL;
    size = 0U;
    desc.script_size = 0U;
    CHECK(uasset_package_author_object_payload(package, &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == NULL && size == 0U);
    desc.struct_size = 1U;
    CHECK(uasset_package_author_object_payload(package, &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    memset(&coverage, 0, sizeof(coverage));
    CHECK(uasset_package_scan_references(package, &coverage, &error) == UASSET_OK);
    CHECK(coverage.struct_size == sizeof(coverage) && coverage.payloads_covered == 1U);
    memset(&maps, 0, sizeof(maps));
    maps.struct_size = sizeof(maps);
    CHECK(uasset_package_remap_references(package, &maps, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    maps.struct_size = 1U;
    CHECK(uasset_package_remap_references(package, &maps, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_refresh_dependencies(package, &error) == UASSET_OK);
    {
        uint8_t* out_data = &sentinel;
        size_t out_size = 99U;
        CHECK(uasset_package_author_object_payload(NULL, &desc, &out_data, &out_size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(out_data == &sentinel && out_size == 99U);
    }
    uasset_package_release(package);
}

int main(void) {
    test_transaction_commit_and_reopen();
    test_transaction_rollback_and_failure();
    test_modify_duplicate_remove();
    test_payload_authoring_and_references();
    return GFailures == 0 ? 0 : 1;
}
