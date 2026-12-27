// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_NAMES = 12, MAX_PAYLOAD = 128, OUTPUT_MAX = 2048 };

static void put32(uint8_t* bytes, size_t* pos, uint32_t value) {
    unsigned index = 0U;
    for (index = 0U; index < 4U; ++index) {
        bytes[(*pos)++] = (uint8_t)((value >> (8U * index)) & 0xFFU);
    }
}

static void put_name(uint8_t* bytes, size_t* pos, uint32_t index, uint32_t number) {
    put32(bytes, pos, index);
    put32(bytes, pos, number);
}

/* Minimal root class stream: root control 0x00 and None FName. */
static size_t append_script(uint8_t* bytes, size_t* pos) {
    const size_t start = *pos;
    bytes[(*pos)++] = 0U;
    put_name(bytes, pos, 0U, 0U);
    return *pos - start;
}

static size_t append_marker(uint8_t* bytes, size_t* pos, int has_guid) {
    const size_t start = *pos;
    put32(bytes, pos, has_guid ? 1U : 0U);
    if (has_guid) {
        put32(bytes, pos, 0x11223344U);
        put32(bytes, pos, 0x55667788U);
        put32(bytes, pos, 0x99AABBCCU);
        put32(bytes, pos, 0xDDEEFF00U);
    }
    return *pos - start;
}

typedef struct fixture {
    uasset_package* package;
    uint8_t payload[MAX_PAYLOAD];
    size_t payload_size;
} fixture;

static int make_fixture(fixture* out, const char* package_path, const char* class_name,
                        const uint8_t* payload, size_t payload_size, int32_t class_index,
                        int64_t script_start, int64_t script_end, uint32_t object_flags,
                        const char* declared_class_name) {
    const char* names[MAX_NAMES];
    uint32_t name_indices[MAX_NAMES];
    size_t name_count = 0U;
    uint32_t index = 0U;
    uint32_t package_name_index = 1U;
    uint32_t class_object_index = 0U;
    uint32_t asset_index = 0U;
    uint32_t declared_class_index = 0U;
    size_t i = 0U;
    memset(out, 0, sizeof(*out));
    memset(name_indices, 0, sizeof(name_indices));
    if (payload_size > sizeof(out->payload)) {
        return 0;
    }
    out->package = uasset_package_create(NULL);
    if (out->package == NULL) {
        return 0;
    }
    names[name_count++] = "None";
    names[name_count++] = "/Script/CoreUObject";
    names[name_count++] = "Package";
    names[name_count++] = "Class";
    names[name_count++] = class_name;
    names[name_count++] = "Asset";
    names[name_count++] = package_path;
    names[name_count++] = declared_class_name;
    for (i = 0U; i < name_count; ++i) {
        if (uasset_package_add_name(out->package, names[i], &name_indices[i], NULL) != UASSET_OK) {
            uasset_package_release(out->package);
            out->package = NULL;
            return 0;
        }
    }
    class_object_index = name_indices[4U];
    asset_index = name_indices[5U];
    package_name_index = name_indices[6U];
    declared_class_index = name_indices[7U];
    {
        uasset_import_info import;
        memset(&import, 0, sizeof(import));
        import.class_package.index = name_indices[1U];
        import.class_name.index = name_indices[2U];
        import.object_name.index = package_name_index;
        if (uasset_package_add_import(out->package, &import, &index, NULL) != UASSET_OK ||
            index != 0U) {
            uasset_package_release(out->package);
            out->package = NULL;
            return 0;
        }
        import.class_name.index = declared_class_index;
        import.object_name.index = class_object_index;
        import.outer_index = -1;
        if (uasset_package_add_import(out->package, &import, &index, NULL) != UASSET_OK ||
            index != 1U) {
            uasset_package_release(out->package);
            out->package = NULL;
            return 0;
        }
    }
    {
        uasset_export_info entry;
        memset(&entry, 0, sizeof(entry));
        entry.class_index = class_index;
        entry.object_name.index = class_index == 0 ? class_object_index : asset_index;
        entry.first_export_dependency = -1;
        entry.object_flags = object_flags;
        entry.script_serialization_start_offset = script_start;
        entry.script_serialization_end_offset = script_end;
        memcpy(out->payload, payload, payload_size);
        out->payload_size = payload_size;
        if (uasset_package_add_export(out->package, &entry, payload, payload_size, &index, NULL) !=
                UASSET_OK ||
            index != 0U) {
            uasset_package_release(out->package);
            out->package = NULL;
            return 0;
        }
    }
    return 1;
}

static int expect_status(uasset_status actual, uasset_status expected, const char* label,
                         int line) {
    if (actual != expected) {
        fprintf(stderr, "line %d (%s): status %d, expected %d\n", line, label, (int)actual,
                (int)expected);
        return 0;
    }
    return 1;
}

static int test_ordinary_object(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    fixture f;
    uasset_object_payload* object = NULL;
    uasset_object_payload_info info;
    uasset_string path;
    payload[pos++] = 0xAAU;
    payload[pos++] = 0xBBU;
    append_script(payload, &pos);
    script_end = pos;
    append_marker(payload, &pos, 1);
    payload[pos++] = 0xCCU;
    payload[pos++] = 0xDDU;
    payload[pos++] = 0xEEU;
    if (!make_fixture(&f, "/Script/CoreUObject", "Object", payload, pos, -2, 2, (int64_t)script_end,
                      0U, "Class")) {
        return 0;
    }
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, NULL),
                       UASSET_OK, "decode ordinary object", __LINE__)) {
        uasset_package_release(f.package);
        return 0;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_object_payload_get_info(object, &info, NULL) != UASSET_OK ||
        info.struct_size != sizeof(info) || info.family != UASSET_OBJECT_PAYLOAD_OBJECT ||
        info.payload_size != pos || info.prefix_offset != 0U || info.prefix_size != 2U ||
        info.script_offset != 2U || info.script_size != 9U || info.marker_offset != 11U ||
        info.marker_size != 20U || info.native_tail_offset != 31U || info.native_tail_size != 3U ||
        !info.has_script_offset_fields || !info.has_script_block || !info.has_lazy_marker ||
        !info.has_lazy_guid || info.is_class_default_object ||
        info.lazy_guid_words[0] != 0x11223344U || info.lazy_guid_words[3] != 0xDDEEFF00U ||
        info.prefix_size + info.script_size + info.marker_size + info.native_tail_size !=
            info.payload_size) {
        fprintf(stderr, "ordinary object framing mismatch line %d\n", __LINE__);
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    memset(&path, 0, sizeof(path));
    if (uasset_object_payload_get_class_path(object, &path, NULL) != UASSET_OK ||
        path.length != strlen("/Script/CoreUObject.Object") ||
        memcmp(path.data, "/Script/CoreUObject.Object", path.length) != 0) {
        fprintf(stderr, "ordinary object path mismatch\n");
        uasset_string_release(&path);
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    uasset_string_release(&path);
    uasset_object_payload_release(object);
    uasset_package_release(f.package);
    return 1;
}

static int test_exact_uclass(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    fixture f;
    uasset_object_payload* object = NULL;
    uasset_object_payload_info info;
    uasset_string path;
    append_marker(payload, &pos, 1);
    payload[pos++] = 0x11U;
    payload[pos++] = 0x22U;
    if (!make_fixture(&f, "/Script/CoreUObject", "Class", payload, pos, 0, 0, 0, 0U, "Class")) {
        return 0;
    }
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, NULL),
                       UASSET_OK, "decode exact UClass", __LINE__)) {
        uasset_package_release(f.package);
        return 0;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_object_payload_get_info(object, &info, NULL) != UASSET_OK ||
        info.family != UASSET_OBJECT_PAYLOAD_EXACT_UCLASS || info.script_offset != 0U ||
        info.script_size != 0U || info.has_script_block || info.marker_offset != 0U ||
        info.marker_size != 20U || !info.has_lazy_guid || info.native_tail_offset != 20U ||
        info.native_tail_size != 2U || info.lazy_guid_words[1] != 0x55667788U) {
        fprintf(stderr, "exact UClass framing mismatch line %d\n", __LINE__);
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    memset(&path, 0, sizeof(path));
    if (uasset_object_payload_get_class_path(object, &path, NULL) != UASSET_OK ||
        path.length != 0U) {
        fprintf(stderr, "exact UClass path mismatch\n");
        uasset_string_release(&path);
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    uasset_string_release(&path);
    uasset_object_payload_release(object);
    uasset_package_release(f.package);
    return 1;
}

static int test_cdo_body(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    fixture f;
    uasset_object_payload* object = NULL;
    uasset_object_payload_info info;
    payload[pos++] = 0x01U;
    payload[pos++] = 0x02U;
    append_script(payload, &pos);
    script_end = pos;
    payload[pos++] = 0x7EU;
    if (!make_fixture(&f, "/Script/CoreUObject", "Object", payload, pos, -2, 2, (int64_t)script_end,
                      0x10U, "Class")) {
        return 0;
    }
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, NULL),
                       UASSET_OK, "decode CDO", __LINE__)) {
        uasset_package_release(f.package);
        return 0;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_object_payload_get_info(object, &info, NULL) != UASSET_OK ||
        !info.is_class_default_object || info.script_offset != 2U || info.script_size != 9U ||
        info.marker_offset != 0U || info.marker_size != 0U || !info.has_script_block ||
        info.has_lazy_marker || info.has_lazy_guid || info.prefix_size != 2U ||
        info.native_tail_offset != 11U || info.native_tail_size != 1U ||
        info.object_flags != 0x10U) {
        fprintf(stderr, "CDO framing mismatch line %d\n", __LINE__);
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    uasset_object_payload_release(object);
    uasset_package_release(f.package);
    return 1;
}

static int test_blueprint_generated_class(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    fixture f;
    uasset_object_payload* object = NULL;
    uasset_object_payload_info info;
    uasset_string path;
    payload[pos++] = 0x42U;
    append_script(payload, &pos);
    script_end = pos;
    append_marker(payload, &pos, 0);
    payload[pos++] = 0x99U;
    if (!make_fixture(&f, "/Script/Engine", "BlueprintGeneratedClass", payload, pos, -2, 1,
                      (int64_t)script_end, 0U, "Class")) {
        return 0;
    }
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, NULL),
                       UASSET_OK, "decode BGC", __LINE__)) {
        uasset_package_release(f.package);
        return 0;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_object_payload_get_info(object, &info, NULL) != UASSET_OK ||
        info.family != UASSET_OBJECT_PAYLOAD_CLASS || info.prefix_size != 1U ||
        info.script_offset != 1U || info.script_size != 9U || info.marker_offset != 10U ||
        info.marker_size != 4U || !info.has_lazy_marker || info.has_lazy_guid ||
        info.native_tail_offset != 14U || info.native_tail_size != 1U) {
        fprintf(stderr, "BGC framing mismatch line %d\n", __LINE__);
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    memset(&path, 0, sizeof(path));
    if (uasset_object_payload_get_class_path(object, &path, NULL) != UASSET_OK ||
        path.length != strlen("/Script/Engine.BlueprintGeneratedClass") ||
        memcmp(path.data, "/Script/Engine.BlueprintGeneratedClass", path.length) != 0) {
        fprintf(stderr, "BGC path mismatch\n");
        uasset_string_release(&path);
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    uasset_string_release(&path);
    uasset_object_payload_release(object);
    uasset_package_release(f.package);
    return 1;
}

static int test_malformed_and_unchanged(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    fixture f;
    uasset_object_payload* sentinel = (uasset_object_payload*)(uintptr_t)1U;
    uasset_object_payload* object = sentinel;
    uasset_error error;
    int i = 0;
    append_script(payload, &pos);
    script_end = pos;
    put32(payload, &pos, 2U);
    if (!make_fixture(&f, "/Script/CoreUObject", "Object", payload, pos, -2, 0, (int64_t)script_end,
                      0U, "Class")) {
        return 0;
    }
    memset(&error, 0, sizeof(error));
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, &error),
                       UASSET_ERROR_MALFORMED_PROPERTY, "bad marker bool", __LINE__) ||
        object != sentinel || error.code != UASSET_ERROR_MALFORMED_PROPERTY) {
        uasset_package_release(f.package);
        return 0;
    }
    uasset_package_release(f.package);

    pos = 0U;
    append_script(payload, &pos);
    put32(payload, &pos, 1U);
    put32(payload, &pos, 0x12345678U);
    if (!make_fixture(&f, "/Script/CoreUObject", "Object", payload, pos, -2, 0, (int64_t)script_end,
                      0U, "Class")) {
        return 0;
    }
    object = sentinel;
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, &error),
                       UASSET_ERROR_MALFORMED_PROPERTY, "truncated guid", __LINE__) ||
        object != sentinel) {
        uasset_package_release(f.package);
        return 0;
    }
    uasset_package_release(f.package);

    pos = 0U;
    append_script(payload, &pos);
    put32(payload, &pos, 1U);
    for (i = 0; i < 4; ++i) {
        put32(payload, &pos, 0U);
    }
    if (!make_fixture(&f, "/Script/CoreUObject", "Object", payload, pos, -2, 0, (int64_t)script_end,
                      0U, "Class")) {
        return 0;
    }
    object = sentinel;
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, &error),
                       UASSET_ERROR_MALFORMED_PROPERTY, "zero guid", __LINE__) ||
        object != sentinel) {
        uasset_package_release(f.package);
        return 0;
    }
    uasset_package_release(f.package);

    pos = 0U;
    append_marker(payload, &pos, 0);
    if (!make_fixture(&f, "/Script/CoreUObject", "Class", payload, pos, 0, 0, 4, 0U, "Class")) {
        return 0;
    }
    object = sentinel;
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, &error),
                       UASSET_ERROR_MALFORMED_PROPERTY, "exact class script range", __LINE__) ||
        object != sentinel) {
        uasset_package_release(f.package);
        return 0;
    }
    uasset_package_release(f.package);
    return 1;
}

static int test_preservation_roundtrip(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    fixture f;
    uasset_error error;
    uint8_t* written = NULL;
    size_t written_size = 0U;
    uint8_t copy[OUTPUT_MAX];
    uasset_package* reopened = NULL;
    const uint8_t* stored = NULL;
    size_t stored_size = 0U;
    uasset_object_payload* object = NULL;
    uasset_object_payload_info info;
    payload[pos++] = 0x55U;
    append_script(payload, &pos);
    script_end = pos;
    append_marker(payload, &pos, 0);
    payload[pos++] = 0x66U;
    if (!make_fixture(&f, "/Script/CoreUObject", "Object", payload, pos, -2, 1, (int64_t)script_end,
                      0U, "Class")) {
        return 0;
    }
    memset(&error, 0, sizeof(error));
    if (uasset_package_write_memory(f.package, NULL, &written, &written_size, &error) !=
        UASSET_OK) {
        fprintf(stderr, "write memory failed: %s\n", error.message);
        uasset_package_release(f.package);
        return 0;
    }
    if (written == NULL || written_size > sizeof(copy)) {
        uasset_buffer_release(written);
        uasset_package_release(f.package);
        return 0;
    }
    memcpy(copy, written, written_size);
    uasset_buffer_release(written);
    uasset_package_release(f.package);
    reopened = uasset_package_open_memory(copy, written_size, NULL, &error);
    if (reopened == NULL) {
        fprintf(stderr, "reopen failed: %s\n", error.message);
        return 0;
    }
    if (uasset_package_get_export_payload(reopened, 0U, &stored, &stored_size, &error) !=
            UASSET_OK ||
        stored_size != pos || memcmp(stored, payload, pos) != 0) {
        fprintf(stderr, "payload changed across write/reopen\n");
        uasset_package_release(reopened);
        return 0;
    }
    if (!expect_status(uasset_package_decode_object_payload(reopened, 0U, &object, &error),
                       UASSET_OK, "decode reopened object", __LINE__)) {
        uasset_package_release(reopened);
        return 0;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_object_payload_get_info(object, &info, NULL) != UASSET_OK ||
        info.script_offset != 1U || info.marker_offset != 10U || info.native_tail_offset != 14U ||
        info.native_tail_size != 1U) {
        fprintf(stderr, "reopened framing mismatch\n");
        uasset_object_payload_release(object);
        uasset_package_release(reopened);
        return 0;
    }
    uasset_object_payload_release(object);
    uasset_package_release(reopened);
    return 1;
}

static int test_guid_remap(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    fixture f;
    uasset_object_payload* object = NULL;
    uasset_lazy_guid_remap_entry entry;
    uint32_t words[4] = {0U, 0U, 0U, 0U};
    uint8_t remapped = 0U;
    uint32_t selected = 0U;
    uasset_error error;
    append_script(payload, &pos);
    script_end = pos;
    append_marker(payload, &pos, 1);
    if (!make_fixture(&f, "/Script/CoreUObject", "Object", payload, pos, -2, 0, (int64_t)script_end,
                      0U, "Class")) {
        return 0;
    }
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, NULL),
                       UASSET_OK, "decode remap object", __LINE__)) {
        uasset_package_release(f.package);
        return 0;
    }
    memset(&entry, 0, sizeof(entry));
    entry.from_words[0] = 0x11223344U;
    entry.from_words[1] = 0x55667788U;
    entry.from_words[2] = 0x99AABBCCU;
    entry.from_words[3] = 0xDDEEFF00U;
    entry.to_words[0] = 1U;
    entry.to_words[1] = 2U;
    entry.to_words[2] = 3U;
    entry.to_words[3] = 4U;
    if (uasset_object_payload_classify_guid_remap(object, &entry, 1U, words, &remapped, &selected,
                                                  NULL) != UASSET_OK ||
        !remapped || selected != 0U || words[0] != 1U || words[3] != 4U) {
        fprintf(stderr, "guid remap match failed\n");
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    entry.from_words[0] = 0xDEADBEEFU;
    remapped = 1U;
    selected = 0U;
    if (uasset_object_payload_classify_guid_remap(object, &entry, 1U, words, &remapped, &selected,
                                                  NULL) != UASSET_OK ||
        remapped || selected != UINT32_MAX || words[0] != 0x11223344U) {
        fprintf(stderr, "guid remap mismatch failed\n");
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    /* Matching entry with zero target is rejected with outputs unchanged. */
    entry.from_words[0] = 0x11223344U;
    entry.from_words[1] = 0x55667788U;
    entry.from_words[2] = 0x99AABBCCU;
    entry.from_words[3] = 0xDDEEFF00U;
    memset(&entry.to_words, 0, sizeof(entry.to_words));
    words[0] = 77U;
    remapped = 7U;
    selected = 7U;
    memset(&error, 0, sizeof(error));
    if (uasset_object_payload_classify_guid_remap(object, &entry, 1U, words, &remapped, &selected,
                                                  &error) != UASSET_ERROR_INVALID_ARGUMENT ||
        words[0] != 77U || remapped != 7U || selected != 7U) {
        fprintf(stderr, "zero remap target refusal failed\n");
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    uasset_object_payload_release(object);
    uasset_package_release(f.package);
    return 1;
}

static int test_field_payload(void) {
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    fixture f;
    uasset_object_payload* object = NULL;
    uasset_object_payload_info info;
    payload[pos++] = 0xAAU;
    append_script(payload, &pos);
    script_end = pos;
    append_marker(payload, &pos, 0);
    payload[pos++] = 0xBBU;
    if (!make_fixture(&f, "/Script/CoreUObject", "Field", payload, pos, -2, 1, (int64_t)script_end,
                      0U, "Class")) {
        return 0;
    }
    if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, NULL),
                       UASSET_OK, "decode UField payload", __LINE__)) {
        uasset_package_release(f.package);
        return 0;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_object_payload_get_info(object, &info, NULL) != UASSET_OK ||
        info.family != UASSET_OBJECT_PAYLOAD_FIELD || info.prefix_size != 1U ||
        info.native_tail_offset != 14U || info.native_tail_size != 1U) {
        fprintf(stderr, "UField payload framing mismatch line %d\n", __LINE__);
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
        return 0;
    }
    uasset_object_payload_release(object);
    uasset_package_release(f.package);
    return 1;
}

static int test_identity_rejections(void) {
    struct case_row {
        const char* package_path;
        const char* class_name;
        const char* declared_class_name;
    };
    static const struct case_row cases[] = {
        {"/Script/CoreUObject", "Object", "Function"},
        {"/Script/CoreUObject", "ScriptStruct", "Function"},
        {"/Script/CoreUObject", "Function", "ScriptStruct"},
        {"/Script/CoreUObject", "Field", "Function"},
        {"/Script/Engine", "BlueprintGeneratedClass", "Function"},
    };
    uint8_t payload[MAX_PAYLOAD];
    size_t pos = 0U;
    size_t script_end = 0U;
    size_t i = 0U;
    append_script(payload, &pos);
    script_end = pos;
    append_marker(payload, &pos, 0);
    payload[pos++] = 0xCCU;
    for (i = 0U; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fixture f;
        uasset_object_payload* object = NULL;
        uasset_object_payload_info info;
        if (!make_fixture(&f, cases[i].package_path, cases[i].class_name, payload, pos, -2, 0,
                          (int64_t)script_end, 0U, cases[i].declared_class_name)) {
            return 0;
        }
        if (!expect_status(uasset_package_decode_object_payload(f.package, 0U, &object, NULL),
                           UASSET_OK, "decode wrong identity", __LINE__)) {
            uasset_package_release(f.package);
            return 0;
        }
        memset(&info, 0, sizeof(info));
        if (uasset_object_payload_get_info(object, &info, NULL) != UASSET_OK ||
            info.family != UASSET_OBJECT_PAYLOAD_UNKNOWN) {
            fprintf(stderr, "wrong class identity accepted line %d\n", __LINE__);
            uasset_object_payload_release(object);
            uasset_package_release(f.package);
            return 0;
        }
        uasset_object_payload_release(object);
        uasset_package_release(f.package);
    }
    return 1;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    if (!test_ordinary_object() || !test_exact_uclass() || !test_cdo_body() ||
        !test_blueprint_generated_class() || !test_field_payload() || !test_identity_rejections() ||
        !test_malformed_and_unchanged() || !test_preservation_roundtrip() || !test_guid_remap()) {
        return 1;
    }
    return 0;
}
