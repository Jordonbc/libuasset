// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/class_schema.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct wire {
    uint8_t bytes[1024];
    size_t pos;
} wire;

static void put_u8(wire* w, uint8_t value) {
    w->bytes[w->pos++] = value;
}
static void put_u16(wire* w, uint16_t value) {
    w->bytes[w->pos++] = (uint8_t)(value & 0xFFU);
    w->bytes[w->pos++] = (uint8_t)((value >> 8U) & 0xFFU);
}
static void put_u32(wire* w, uint32_t value) {
    unsigned i = 0U;
    for (i = 0U; i < 4U; ++i) {
        w->bytes[w->pos++] = (uint8_t)((value >> (8U * i)) & 0xFFU);
    }
}
static void put_i32(wire* w, int32_t value) {
    put_u32(w, (uint32_t)value);
}
static void put_u64(wire* w, uint64_t value) {
    put_u32(w, (uint32_t)(value & 0xFFFFFFFFULL));
    put_u32(w, (uint32_t)(value >> 32U));
}
static void put_f64(wire* w, double value) {
    uint64_t bits = 0U;
    memcpy(&bits, &value, sizeof(bits));
    put_u64(w, bits);
}
static void put_name(wire* w, uint32_t index) {
    put_u32(w, index);
    put_u32(w, 0U);
}
static void put_fstring(wire* w, const char* text) {
    const size_t length = strlen(text);
    put_u32(w, (uint32_t)(length + 1U));
    memcpy(w->bytes + w->pos, text, length);
    w->pos += length;
    w->bytes[w->pos++] = 0U;
}

static int make_fixture(const char* class_object_name, const wire* payload, size_t script_start,
                        size_t script_end, uasset_package** out_package) {
    const char* names[9] = {"None",  "/Script/CoreUObject", "Package",         "Class",  "Object",
                            "Asset", "/Script/TestModule",  class_object_name, "TagName"};
    uint32_t ni[9];
    size_t i = 0U;
    uasset_error error;
    uasset_package* package = NULL;
    uint32_t index = 0U;
    uasset_import_info import;
    uasset_export_info entry;
    memset(&error, 0, sizeof(error));
    package = uasset_package_create(&error);
    if (package == NULL) {
        return 0;
    }
    for (i = 0U; i < 9U; ++i) {
        if (uasset_package_add_name(package, names[i], &ni[i], &error) != UASSET_OK) {
            goto fail;
        }
    }
    if (ni[0] != 0U || ni[8] != 8U) {
        goto fail;
    }
    memset(&import, 0, sizeof(import));
    import.class_package.index = ni[1];
    import.class_name.index = ni[2];
    import.object_name.index = ni[6];
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        goto fail;
    }
    import.class_name.index = ni[3];
    import.object_name.index = ni[7];
    import.outer_index = -1;
    if (uasset_package_add_import(package, &import, &index, &error) != UASSET_OK) {
        goto fail;
    }
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = ni[5];
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = (int64_t)script_start;
    entry.script_serialization_end_offset = (int64_t)script_end;
    if (uasset_package_add_export(package, &entry, payload->bytes, payload->pos, &index, &error) !=
        UASSET_OK) {
        goto fail;
    }
    *out_package = package;
    return 1;
fail:
    uasset_package_release(package);
    return 0;
}

static void build_payload(wire* payload, size_t* out_prefix_size, size_t* out_script_end) {
    memset(payload, 0, sizeof(*payload));
    put_u32(payload, 0x11223344U);
    put_name(payload, 8U);
    put_fstring(payload, "Hello");
    put_u16(payload, 1U);
    put_u16(payload, 2U);
    put_i32(payload, -1); /* package ref import 0 */
    put_i32(payload, -7); /* nested signed */
    put_u8(payload, 9U);  /* nested byte */
    *out_prefix_size = payload->pos;
    put_u8(payload, 0U);   /* root class control */
    put_name(payload, 0U); /* None terminator */
    *out_script_end = payload->pos;
    put_u32(payload, 0U); /* lazy marker without GUID */
    put_f64(payload, 2.5);
    put_u8(payload, 0xAAU);
    put_u8(payload, 0xBBU);
}

static uasset_status register_main(uasset_class_schema_registry* registry) {
    uasset_error error;
    uasset_class_layout_field inner[2];
    uasset_class_layout_field main_fields[8];
    memset(&error, 0, sizeof(error));
    memset(inner, 0, sizeof(inner));
    inner[0].name = "signed";
    inner[0].kind = UASSET_CLASS_FIELD_INT32;
    inner[0].repeat_count = 1U;
    inner[1].name = "byte";
    inner[1].kind = UASSET_CLASS_FIELD_UINT8;
    inner[1].repeat_count = 1U;
    if (uasset_class_schema_registry_register_layout(registry, "Inner", inner, 2U, &error) !=
        UASSET_OK) {
        return UASSET_ERROR_INTERNAL;
    }
    memset(main_fields, 0, sizeof(main_fields));
    main_fields[0].name = "magic";
    main_fields[0].kind = UASSET_CLASS_FIELD_UINT32;
    main_fields[0].repeat_count = 1U;
    main_fields[1].name = "tag";
    main_fields[1].kind = UASSET_CLASS_FIELD_FNAME;
    main_fields[1].repeat_count = 1U;
    main_fields[2].name = "label";
    main_fields[2].kind = UASSET_CLASS_FIELD_FSTRING;
    main_fields[2].repeat_count = 1U;
    main_fields[3].name = "value";
    main_fields[3].kind = UASSET_CLASS_FIELD_UINT16;
    main_fields[3].repeat_count = 2U;
    main_fields[4].name = "import_ref";
    main_fields[4].kind = UASSET_CLASS_FIELD_PACKAGE_REF;
    main_fields[4].repeat_count = 1U;
    main_fields[5].name = "inner";
    main_fields[5].kind = UASSET_CLASS_FIELD_NESTED_LAYOUT;
    main_fields[5].repeat_count = 1U;
    main_fields[5].nested_layout_name = "Inner";
    main_fields[6].kind = UASSET_CLASS_FIELD_TAGGED_STREAM_BOUNDARY;
    main_fields[6].repeat_count = 1U;
    main_fields[7].name = "after";
    main_fields[7].kind = UASSET_CLASS_FIELD_FLOAT64;
    main_fields[7].repeat_count = 1U;
    return uasset_class_schema_registry_register_layout(registry, "Main", main_fields, 8U, &error);
}

static uasset_status register_class(uasset_class_schema_registry* registry, const char* class_path,
                                    const char* layout, int32_t min_ue5, int32_t max_ue5,
                                    uint8_t allow_prefix, uint8_t allow_tail) {
    uasset_error error;
    uasset_class_layout_registration registration;
    memset(&error, 0, sizeof(error));
    memset(&registration, 0, sizeof(registration));
    registration.struct_size = sizeof(registration);
    registration.class_path = class_path;
    registration.layout_name = layout;
    registration.min_ue5 = min_ue5;
    registration.max_ue5 = max_ue5;
    registration.allow_opaque_prefix = allow_prefix;
    registration.allow_opaque_tail = allow_tail;
    return uasset_class_schema_registry_register_class(registry, &registration, &error);
}

static int test_registered_layout(void) {
    uasset_error error;
    uasset_class_schema_registry* registry = NULL;
    wire payload;
    size_t prefix_size = 0U;
    size_t script_end = 0U;
    uasset_package* package = NULL;
    uasset_class_object_decode* decode = NULL;
    uasset_class_object_decode_info info;
    uasset_class_decoded_field_info field;
    uasset_string text;
    uint32_t i = 0U;
    memset(&error, 0, sizeof(error));
    build_payload(&payload, &prefix_size, &script_end);
    if (!make_fixture("TestAsset", &payload, prefix_size, script_end, &package)) {
        return 0;
    }
    registry = uasset_class_schema_registry_create(&error);
    if (registry == NULL || register_main(registry) != UASSET_OK) {
        goto fail;
    }
    /* Version range mismatch refuses before registration for 1018. */
    if (register_class(registry, "/Script/TestModule.TestAsset", "Main", 1000, 1010, 0U, 1U) !=
        UASSET_OK) {
        goto fail;
    }
    decode = (uasset_class_object_decode*)(uintptr_t)1U;
    if (uasset_package_decode_class_layout(package, registry, 0U, &decode, &error) !=
            UASSET_ERROR_UNSUPPORTED_OPERATION ||
        decode != (uasset_class_object_decode*)(uintptr_t)1U) {
        fprintf(stderr, "version mismatch refusal failed\n");
        goto fail;
    }
    decode = NULL;
    if (register_class(registry, "/Script/TestModule.TestAsset", "Main", 1018, 1018, 0U, 1U) !=
            UASSET_OK ||
        register_class(registry, "/Script/TestModule.TestAsset", "Main", 1015, 1018, 0U, 1U) !=
            UASSET_ERROR_INVALID_ARGUMENT) {
        fprintf(stderr, "overlapping class range check failed\n");
        goto fail;
    }
    if (uasset_package_decode_class_layout(package, registry, 0U, &decode, &error) != UASSET_OK ||
        decode == NULL) {
        fprintf(stderr, "class layout decode failed: %s\n", error.message);
        goto fail;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_class_object_decode_get_info(decode, &info, &error) != UASSET_OK ||
        info.struct_size != sizeof(info) || info.export_index != 0U ||
        info.family != UASSET_OBJECT_PAYLOAD_UNKNOWN || info.version_ue5 != 1018U ||
        info.field_count != 10U || info.has_script_block != 1U || !info.allow_opaque_tail ||
        info.opaque_tail_size != 2U || info.opaque_tail_offset + 2U != payload.pos ||
        info.payload_size != payload.pos || info.opaque_prefix_size != 0U) {
        fprintf(stderr, "class decode info mismatch\n");
        goto fail;
    }
    memset(&text, 0, sizeof(text));
    if (uasset_class_object_decode_get_class_path(decode, &text, &error) != UASSET_OK ||
        text.length != strlen("/Script/TestModule.TestAsset") ||
        memcmp(text.data, "/Script/TestModule.TestAsset", text.length) != 0) {
        uasset_string_release(&text);
        goto fail;
    }
    uasset_string_release(&text);
    memset(&text, 0, sizeof(text));
    if (uasset_class_object_decode_get_layout_name(decode, &text, &error) != UASSET_OK ||
        text.length != 4U || memcmp(text.data, "Main", 4U) != 0) {
        uasset_string_release(&text);
        goto fail;
    }
    uasset_string_release(&text);
    if (uasset_class_object_decode_field_count(decode) != 10U) {
        goto fail;
    }
    const struct {
        uint32_t kind;
        uint32_t parent;
        int64_t signed_value;
        uint64_t unsigned_value;
    } expected[] = {
        {UASSET_CLASS_FIELD_UINT32, UINT32_MAX, 0, 0x11223344U},
        {UASSET_CLASS_FIELD_FNAME, UINT32_MAX, 0, 0},
        {UASSET_CLASS_FIELD_FSTRING, UINT32_MAX, 0, 0},
        {UASSET_CLASS_FIELD_UINT16, UINT32_MAX, 0, 1U},
        {UASSET_CLASS_FIELD_UINT16, UINT32_MAX, 0, 2U},
        {UASSET_CLASS_FIELD_PACKAGE_REF, UINT32_MAX, -1, 0},
        {UASSET_CLASS_FIELD_NESTED_LAYOUT, UINT32_MAX, 0, 0},
        {UASSET_CLASS_FIELD_INT32, 6U, -7, 0},
        {UASSET_CLASS_FIELD_UINT8, 6U, 0, 9U},
        {UASSET_CLASS_FIELD_FLOAT64, UINT32_MAX, 0, 0},
    };
    for (i = 0U; i < 10U; ++i) {
        memset(&field, 0, sizeof(field));
        if (uasset_class_object_decode_get_field(decode, i, &field, &error) != UASSET_OK ||
            field.kind != expected[i].kind || field.parent_field != expected[i].parent ||
            field.signed_value != expected[i].signed_value ||
            field.unsigned_value != expected[i].unsigned_value) {
            fprintf(stderr, "field %u mismatch kind=%u parent=%u\n", i, field.kind,
                    field.parent_field);
            goto fail;
        }
    }
    memset(&field, 0, sizeof(field));
    if (uasset_class_object_decode_get_field(decode, 1U, &field, &error) != UASSET_OK ||
        !field.has_name_ref || field.name_ref.index != 8U ||
        uasset_class_object_decode_get_field(decode, 5U, &field, &error) != UASSET_OK ||
        !field.has_package_ref || field.package_ref != -1 ||
        uasset_class_object_decode_get_field(decode, 9U, &field, &error) != UASSET_OK ||
        field.floating_value != 2.5) {
        goto fail;
    }
    memset(&text, 0, sizeof(text));
    if (uasset_class_object_decode_get_field_name(decode, 2U, &text, &error) != UASSET_OK ||
        text.length != 5U || memcmp(text.data, "label", 5U) != 0) {
        uasset_string_release(&text);
        goto fail;
    }
    uasset_string_release(&text);
    memset(&text, 0, sizeof(text));
    if (uasset_class_object_decode_get_field_string(decode, 2U, &text, &error) != UASSET_OK ||
        text.length != 5U || memcmp(text.data, "Hello", 5U) != 0) {
        uasset_string_release(&text);
        goto fail;
    }
    uasset_string_release(&text);
    if (uasset_class_object_decode_get_field_string(decode, 0U, &text, &error) !=
        UASSET_ERROR_UNSUPPORTED_OPERATION) {
        goto fail;
    }
    uasset_class_object_decode_release(decode);
    decode = NULL;

    /* Strict tail: registered layout without opaque-tail permission refuses. */
    if (register_class(registry, "/Script/TestModule.StrictAsset", "Main", 1018, 1018, 0U, 0U) !=
        UASSET_OK) {
        goto fail;
    }
    uasset_package* strict = NULL;
    if (!make_fixture("StrictAsset", &payload, prefix_size, script_end, &strict)) {
        goto fail;
    }
    decode = (uasset_class_object_decode*)(uintptr_t)1U;
    if (uasset_package_decode_class_layout(strict, registry, 0U, &decode, &error) !=
            UASSET_ERROR_MALFORMED_PROPERTY ||
        decode != (uasset_class_object_decode*)(uintptr_t)1U) {
        fprintf(stderr, "strict tail refusal failed\n");
        uasset_package_release(strict);
        goto fail;
    }
    decode = NULL;
    uasset_package_release(strict);

    /* Opaque prefix allowance classifies leftover bytes before script range. */
    uasset_class_layout_field prefix_fields[3];
    memset(prefix_fields, 0, sizeof(prefix_fields));
    prefix_fields[0].name = "magic";
    prefix_fields[0].kind = UASSET_CLASS_FIELD_UINT32;
    prefix_fields[0].repeat_count = 1U;
    prefix_fields[1].kind = UASSET_CLASS_FIELD_TAGGED_STREAM_BOUNDARY;
    prefix_fields[1].repeat_count = 1U;
    prefix_fields[2].name = "after";
    prefix_fields[2].kind = UASSET_CLASS_FIELD_FLOAT64;
    prefix_fields[2].repeat_count = 1U;
    if (uasset_class_schema_registry_register_layout(registry, "PrefixOpaque", prefix_fields, 3U,
                                                     &error) != UASSET_OK ||
        register_class(registry, "/Script/TestModule.PrefixAsset", "PrefixOpaque", 1018, 1018, 1U,
                       1U) != UASSET_OK) {
        goto fail;
    }
    uasset_package* prefix_pkg = NULL;
    if (!make_fixture("PrefixAsset", &payload, prefix_size, script_end, &prefix_pkg)) {
        goto fail;
    }
    if (uasset_package_decode_class_layout(prefix_pkg, registry, 0U, &decode, &error) !=
            UASSET_OK ||
        decode == NULL) {
        fprintf(stderr, "opaque prefix decode failed: %s\n", error.message);
        uasset_package_release(prefix_pkg);
        goto fail;
    }
    memset(&info, 0, sizeof(info));
    if (uasset_class_object_decode_get_info(decode, &info, &error) != UASSET_OK ||
        info.field_count != 2U || info.opaque_prefix_size != prefix_size - 4U ||
        info.opaque_prefix_offset != 4U || info.opaque_tail_size != 2U ||
        info.opaque_tail_offset + 2U != payload.pos) {
        fprintf(stderr, "opaque prefix info mismatch\n");
        uasset_class_object_decode_release(decode);
        decode = NULL;
        uasset_package_release(prefix_pkg);
        goto fail;
    }
    uasset_class_object_decode_release(decode);
    decode = NULL;
    uasset_package_release(prefix_pkg);

    /* Unknown class path is refused. */
    uasset_package* unknown = NULL;
    if (!make_fixture("UnknownAsset", &payload, prefix_size, script_end, &unknown)) {
        goto fail;
    }
    decode = (uasset_class_object_decode*)(uintptr_t)1U;
    if (uasset_package_decode_class_layout(unknown, registry, 0U, &decode, &error) !=
            UASSET_ERROR_UNSUPPORTED_OPERATION ||
        decode != (uasset_class_object_decode*)(uintptr_t)1U) {
        uasset_package_release(unknown);
        goto fail;
    }
    uasset_package_release(unknown);
    uasset_class_schema_registry_release(registry);
    uasset_package_release(package);
    return 1;
fail:
    uasset_class_object_decode_release(decode);
    uasset_class_schema_registry_release(registry);
    uasset_package_release(package);
    return 0;
}

static int test_malformed_fields(void) {
    uasset_error error;
    uasset_class_schema_registry* registry = NULL;
    uasset_class_layout_field fields[1];
    wire payload;
    uasset_package* package = NULL;
    uasset_class_object_decode* decode = NULL;
    memset(&error, 0, sizeof(error));
    memset(&payload, 0, sizeof(payload));
    put_u32(&payload, 9999U); /* out-of-range package reference */
    const size_t script_start = payload.pos;
    put_u8(&payload, 0U);
    put_name(&payload, 0U);
    const size_t script_end = payload.pos;
    put_u32(&payload, 0U);
    if (!make_fixture("BadAsset", &payload, script_start, script_end, &package)) {
        return 0;
    }
    registry = uasset_class_schema_registry_create(&error);
    if (registry == NULL) {
        goto fail;
    }
    memset(fields, 0, sizeof(fields));
    fields[0].name = "bad";
    fields[0].kind = UASSET_CLASS_FIELD_PACKAGE_REF;
    fields[0].repeat_count = 1U;
    if (uasset_class_schema_registry_register_layout(registry, "Bad", fields, 1U, &error) !=
            UASSET_OK ||
        register_class(registry, "/Script/TestModule.BadAsset", "Bad", 1018, 1018, 0U, 1U) !=
            UASSET_OK) {
        goto fail;
    }
    decode = (uasset_class_object_decode*)(uintptr_t)1U;
    if (uasset_package_decode_class_layout(package, registry, 0U, &decode, &error) !=
            UASSET_ERROR_MALFORMED_PROPERTY ||
        decode != (uasset_class_object_decode*)(uintptr_t)1U) {
        fprintf(stderr, "malformed package ref refusal failed\n");
        goto fail;
    }
    decode = NULL;
    /* Invalid registration shapes. */
    uasset_class_layout_field bad[1];
    memset(bad, 0, sizeof(bad));
    bad[0].name = "";
    bad[0].kind = UASSET_CLASS_FIELD_UINT8;
    bad[0].repeat_count = 1U;
    if (uasset_class_schema_registry_register_layout(registry, "Bad2", bad, 1U, &error) !=
        UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    uasset_class_layout_registration bad_class;
    memset(&bad_class, 0, sizeof(bad_class));
    bad_class.struct_size = sizeof(bad_class);
    bad_class.class_path = "/Script/TestModule.BadAsset";
    bad_class.layout_name = "Missing";
    if (uasset_class_schema_registry_register_class(registry, &bad_class, &error) !=
        UASSET_ERROR_INVALID_ARGUMENT) {
        goto fail;
    }
    uasset_class_schema_registry_release(registry);
    uasset_package_release(package);
    return 1;
fail:
    uasset_class_object_decode_release(decode);
    uasset_class_schema_registry_release(registry);
    uasset_package_release(package);
    return 0;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_registered_layout() && test_malformed_fields() ? 0 : 1;
}
