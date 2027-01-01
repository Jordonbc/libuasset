// SPDX-License-Identifier: MPL-2.0

#include "support/blueprint/blueprint_write_fixture.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

static void test_pin_vectors(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    uint32_t i = 0U;
    static const char* const names[] = {"None",    "/Script/CoreUObject",
                                        "Package", "Class",
                                        "Object",  "Asset",
                                        "PinName", "Cat",
                                        "Sub",     "Member",
                                        "TermCat", "TermSub"};
    for (uint32_t n = 0U; n < sizeof names / sizeof names[0]; ++n) {
        CHECK(uasset_package_add_name(package, names[n], &i, NULL) == UASSET_OK && i == n);
    }
    uasset_import_info imp;
    memset(&imp, 0, sizeof imp);
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(package, &imp, &i, NULL) == UASSET_OK && i == 0U);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(package, &imp, &i, NULL) == UASSET_OK && i == 1U);
    static const uint8_t dummy[1] = {0U};
    uasset_export_info exp;
    memset(&exp, 0, sizeof exp);
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package, &exp, dummy, 1U, &i, NULL) == UASSET_OK && i == 0U);

    const uint8_t ftext[] = {0U, 0U, 0U, 0U, 0xFFU};
    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        for (uint8_t editor = 0U; editor <= 1U; ++editor) {
            bp_format f = modern_format(swapped, editor);
            uasset_blueprint_pin_desc p = pin_desc(-1, 0x11U, 0x22U, 0x33U, 0x44U, 6U, 1U, 7U, 8U);
            if (editor == 0U)
                p.flags = 0U;
            p.friendly_name = ftext;
            p.friendly_name_size = sizeof ftext;
            p.default_text_value = ftext;
            p.default_text_value_size = sizeof ftext;
            uasset_blueprint_pin_ref linked;
            memset(&linked, 0, sizeof linked);
            linked.struct_size = (uint32_t)sizeof linked;
            linked.kind = UASSET_BLUEPRINT_PIN_REF_RECORD;
            linked.owning_node = -1;
            linked.pin_id[0] = 0xA1U;
            linked.pin_id[4] = 0xA2U;
            linked.pin_id[8] = 0xA3U;
            linked.pin_id[12] = 0xA4U;
            p.linked_to = &linked;
            p.linked_to_count = 1U;
            uint8_t* out = NULL;
            size_t out_size = 0U;
            uasset_error error;
            memset(&error, 0, sizeof error);
            CHECK(uasset_blueprint_encode_pin(package, &p, &f, &out, &out_size, &error) ==
                  UASSET_OK);
            wire_buf expected;
            memset(&expected, 0, sizeof expected);
            expected.swapped = swapped;
            expected_pin(&expected, -1, 0x11U, 0x22U, 0x33U, 0x44U, 6U, editor, 1U, 7U, 8U, "Tip",
                         "Default", "Auto", 0xB1U, 1U, 1U);
            CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);

            /* Decode the encoded bytes back with the decoder and compare the identity. */
            uasset_blueprint_pin decoded;
            memset(&decoded, 0, sizeof decoded);
            size_t consumed = 0U;
            CHECK(uasset_blueprint_decode_pin(package, out, out_size, &f, &decoded, &consumed,
                                              &error) == UASSET_OK);
            CHECK(consumed == out_size && decoded.owning_node == -1 && decoded.direction == 1U);
            CHECK(uasset_blueprint_pin_ref_list_count(decoded.linked_to) == 1U);
            uasset_blueprint_pin_release(&decoded);
            uasset_buffer_release(out);

            /* Owning-node array with null and non-null entries. */
            uasset_blueprint_pin_array_entry entries[2];
            memset(entries, 0, sizeof entries);
            entries[0].is_null = 1U;
            entries[1].pin = &p;
            out = NULL;
            out_size = 0U;
            CHECK(uasset_blueprint_encode_pin_array(package, entries, 2U, &f, &out, &out_size,
                                                    &error) == UASSET_OK);
            wire_buf arr;
            memset(&arr, 0, sizeof arr);
            arr.swapped = swapped;
            put_i32(&arr, 2);
            put_bool(&arr, 1);
            put_bool(&arr, 0);
            put_i32(&arr, -1);
            put_guid(&arr, 0x11U, 0x22U, 0x33U, 0x44U);
            put_bytes(&arr, expected.data, expected.size);
            CHECK(out_size == arr.size && memcmp(out, arr.data, arr.size) == 0);
            uasset_blueprint_pin_list* list = NULL;
            consumed = 0U;
            CHECK(uasset_blueprint_decode_pin_array(package, out, out_size, &f, &list, &consumed,
                                                    &error) == UASSET_OK);
            CHECK(consumed == out_size && uasset_blueprint_pin_list_count(list) == 2U);
            uasset_blueprint_pin_list_release(list);
            uasset_buffer_release(out);
        }
    }
    uasset_package_release(package);
}

static void test_ref_vectors(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    uint32_t i = 0U;
    CHECK(uasset_package_add_name(package, "None", &i, NULL) == UASSET_OK && i == 0U);
    CHECK(uasset_package_add_name(package, "A", &i, NULL) == UASSET_OK && i == 1U);
    uasset_import_info imp;
    memset(&imp, 0, sizeof imp);
    imp.class_package.index = 1;
    imp.class_name.index = 1;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(package, &imp, &i, NULL) == UASSET_OK && i == 0U);
    bp_format f = modern_format(0U, 1U);
    uasset_blueprint_pin_ref rec;
    memset(&rec, 0, sizeof rec);
    rec.struct_size = (uint32_t)sizeof rec;
    rec.kind = UASSET_BLUEPRINT_PIN_REF_RECORD;
    rec.owning_node = 0;
    rec.pin_id[0] = 1U;
    rec.pin_id[4] = 2U;
    rec.pin_id[8] = 3U;
    rec.pin_id[12] = 4U;
    uint8_t* out = NULL;
    size_t out_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_encode_pin_ref(package, &rec, &f, &out, &out_size, &error) == UASSET_OK);
    wire_buf expected;
    memset(&expected, 0, sizeof expected);
    put_bool(&expected, 0);
    put_i32(&expected, 0);
    put_guid(&expected, 1U, 2U, 3U, 4U);
    CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);
    uasset_blueprint_pin_ref decoded;
    memset(&decoded, 0, sizeof decoded);
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_ref(package, out, out_size, &f, &decoded, &consumed,
                                          &error) == UASSET_OK);
    CHECK(consumed == out_size && decoded.kind == UASSET_BLUEPRINT_PIN_REF_RECORD &&
          decoded.owning_node == 0 && decoded.pin_id[0] == 1U && decoded.pin_id[12] == 4U);
    uasset_buffer_release(out);

    uasset_blueprint_pin_ref arr[2];
    memset(arr, 0, sizeof arr);
    arr[0].kind = UASSET_BLUEPRINT_PIN_REF_NULL;
    arr[0].struct_size = (uint32_t)sizeof arr[0];
    arr[1] = rec;
    CHECK(uasset_blueprint_encode_pin_ref_array(package, arr, 2U, &f, &out, &out_size, &error) ==
          UASSET_OK);
    wire_buf expected_arr;
    memset(&expected_arr, 0, sizeof expected_arr);
    put_i32(&expected_arr, 2);
    put_bool(&expected_arr, 1);
    put_bool(&expected_arr, 0);
    put_i32(&expected_arr, 0);
    put_guid(&expected_arr, 1U, 2U, 3U, 4U);
    CHECK(out_size == expected_arr.size && memcmp(out, expected_arr.data, expected_arr.size) == 0);
    uasset_blueprint_pin_ref_list* list = NULL;
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_ref_array(package, out, out_size, &f, &list, &consumed,
                                                &error) == UASSET_OK);
    CHECK(consumed == out_size && uasset_blueprint_pin_ref_list_count(list) == 2U);
    uasset_blueprint_pin_ref_list_release(list);
    uasset_buffer_release(out);

    /* Invalid owning node reference and unsupported pre-324 format. */
    uasset_blueprint_pin_ref bad = rec;
    bad.owning_node = 7;
    uint8_t sentinel = 0x5AU;
    uint8_t* bad_out = &sentinel;
    size_t bad_size = 13U;
    CHECK(uasset_blueprint_encode_pin_ref(package, &bad, &f, &bad_out, &bad_size, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(bad_out == &sentinel && bad_size == 13U);
    bp_format old = f;
    old.file_version_ue4 = 323;
    uasset_blueprint_pin_type_desc pt = simple_pin_type(0U, 0U);
    bad_out = &sentinel;
    bad_size = 13U;
    CHECK(uasset_blueprint_encode_pin_type(package, &pt, &old, &bad_out, &bad_size, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(bad_out == &sentinel && bad_size == 13U);
    /* Pre-optimized pin arrays are refused. */
    bp_format pre_opt = f;
    pre_opt.blueprints_object_version = 3;
    uasset_blueprint_pin_array_entry one[1];
    memset(one, 0, sizeof one);
    CHECK(uasset_blueprint_encode_pin_array(package, one, 0U, &pre_opt, &bad_out, &bad_size,
                                            &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_package_release(package);
}

static void test_pin_type_vectors(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    uint32_t i = 0U;
    static const char* const names[] = {"None", "A", "B", "Member", "TermCat", "TermSub"};
    for (uint32_t n = 0U; n < sizeof names / sizeof names[0]; ++n)
        CHECK(uasset_package_add_name(package, names[n], &i, NULL) == UASSET_OK && i == n);
    uasset_import_info imp;
    memset(&imp, 0, sizeof imp);
    imp.class_package.index = 1;
    imp.class_name.index = 1;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(package, &imp, &i, NULL) == UASSET_OK && i == 0U);

    bp_format f = modern_format(0U, 1U);
    uasset_blueprint_pin_type_desc pt = simple_pin_type(1U, 2U);
    pt.pin_sub_category_object = 0;
    uint8_t* out = NULL;
    size_t out_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_encode_pin_type(package, &pt, &f, &out, &out_size, &error) == UASSET_OK);
    wire_buf expected;
    memset(&expected, 0, sizeof expected);
    expected_pin_type(&expected, 1U, 2U);
    CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);
    uasset_blueprint_pin_type decoded;
    memset(&decoded, 0, sizeof decoded);
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, out, out_size, &f, &decoded, &consumed,
                                           &error) == UASSET_OK);
    CHECK(consumed == out_size && decoded.pin_sub_category_object == 0 &&
          decoded.container_type == 0U);
    uasset_blueprint_pin_type_release(&decoded);
    uasset_buffer_release(out);

    /* Map pin type with inline terminal type. */
    uasset_blueprint_pin_type_desc map = simple_pin_type(1U, 2U);
    map.container_type = 3U;
    map.terminal.category.index = 4;
    map.terminal.sub_category.index = 5;
    map.terminal.sub_category_object = 0;
    map.terminal.is_const = 1U;
    CHECK(uasset_blueprint_encode_pin_type(package, &map, &f, &out, &out_size, &error) ==
          UASSET_OK);
    wire_buf expected_map;
    memset(&expected_map, 0, sizeof expected_map);
    put_name(&expected_map, 1U, 0);
    put_name(&expected_map, 2U, 0);
    put_i32(&expected_map, 0);
    put_u8(&expected_map, 3U);
    put_name(&expected_map, 4U, 0);
    put_name(&expected_map, 5U, 0);
    put_i32(&expected_map, 0);
    put_bool(&expected_map, 1);
    put_bool(&expected_map, 0);
    put_bool(&expected_map, 0);
    put_bool(&expected_map, 0);
    put_bool(&expected_map, 0);
    put_i32(&expected_map, 0);
    put_name(&expected_map, 0U, 0);
    put_guid(&expected_map, 0U, 0U, 0U, 0U);
    put_bool(&expected_map, 0);
    put_bool(&expected_map, 0);
    put_bool(&expected_map, 0);
    CHECK(out_size == expected_map.size && memcmp(out, expected_map.data, expected_map.size) == 0);
    memset(&decoded, 0, sizeof decoded);
    CHECK(uasset_blueprint_decode_pin_type(package, out, out_size, &f, &decoded, &consumed,
                                           &error) == UASSET_OK);
    CHECK(consumed == out_size && decoded.container_type == 3U && decoded.has_terminal_type);
    uasset_blueprint_pin_type_release(&decoded);
    uasset_buffer_release(out);
    uasset_package_release(package);
}

static bp_format legacy_format(uint8_t swapped) {
    bp_format f = modern_format(swapped, 0U);
    f.framework_object_version = 25;
    f.blueprints_object_version = 6;
    f.release_object_version = 31;
    f.ue5_main_stream_version = 49;
    f.ue5_release_stream_version = 35;
    return f;
}

static uasset_blueprint_pin_type_desc legacy_pin_type(void) {
    uasset_blueprint_pin_type_desc t;
    memset(&t, 0, sizeof t);
    t.struct_size = (uint32_t)sizeof t;
    t.pin_category_text = "Cat";
    t.pin_category_text_size = 3U;
    t.pin_sub_category_text = "Sub";
    t.pin_sub_category_text_size = 3U;
    t.container_type = 2U;
    t.is_reference = 1U;
    return t;
}

static void expected_legacy_pin_type(wire_buf* w) {
    put_fstring_raw(w, "Cat", 3U);
    put_fstring_raw(w, "Sub", 3U);
    put_i32(w, 0);
    put_bool(w, 0); /* bIsMap */
    put_bool(w, 1); /* bIsSet */
    put_bool(w, 0); /* bIsArray */
    put_bool(w, 1); /* bIsReference */
    put_bool(w, 0); /* bIsWeakPointer */
    put_i32(w, 0);
    put_name(w, 0U, 0);
    put_guid(w, 0U, 0U, 0U, 0U);
    put_bool(w, 0); /* bIsConst */
}

static void test_legacy_pin_vectors(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    uint32_t i = 0U;
    static const char* const names[] = {"None", "Cat", "Sub", "PinName", "TermCat", "TermSub"};
    for (uint32_t n = 0U; n < sizeof names / sizeof names[0]; ++n)
        CHECK(uasset_package_add_name(package, names[n], &i, NULL) == UASSET_OK && i == n);
    uasset_import_info imp;
    memset(&imp, 0, sizeof imp);
    imp.class_package.index = 1;
    imp.class_name.index = 1;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(package, &imp, &i, NULL) == UASSET_OK && i == 0U);

    /* Map terminal type in the pre-26 container-flag branch. */
    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        bp_format map_format = legacy_format(swapped);
        uasset_blueprint_pin_type_desc map_type = legacy_pin_type();
        map_type.container_type = 3U;
        map_type.terminal.category.index = 4;
        map_type.terminal.sub_category.index = 5;
        uint8_t* map_out = NULL;
        size_t map_size = 0U;
        uasset_error map_error;
        memset(&map_error, 0, sizeof map_error);
        CHECK(uasset_blueprint_encode_pin_type(package, &map_type, &map_format, &map_out, &map_size,
                                               &map_error) == UASSET_OK);
        wire_buf expected_map;
        memset(&expected_map, 0, sizeof expected_map);
        expected_map.swapped = swapped;
        put_fstring_raw(&expected_map, "Cat", 3U);
        put_fstring_raw(&expected_map, "Sub", 3U);
        put_i32(&expected_map, 0);
        put_bool(&expected_map, 1); /* bIsMap */
        put_fstring_raw(&expected_map, "TermCat", 7U);
        put_fstring_raw(&expected_map, "TermSub", 7U);
        put_i32(&expected_map, 0);
        put_bool(&expected_map, 0);
        put_bool(&expected_map, 0);
        put_bool(&expected_map, 0); /* bIsSet */
        put_bool(&expected_map, 0); /* bIsArray */
        put_bool(&expected_map, 1); /* bIsReference */
        put_bool(&expected_map, 0);
        put_i32(&expected_map, 0);
        put_name(&expected_map, 0U, 0);
        put_guid(&expected_map, 0U, 0U, 0U, 0U);
        put_bool(&expected_map, 0);
        CHECK(map_size == expected_map.size &&
              memcmp(map_out, expected_map.data, expected_map.size) == 0);
        uasset_buffer_release(map_out);
    }

    const uint8_t ftext[] = {0U, 0U, 0U, 0U, 0xFFU};
    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        bp_format f = legacy_format(swapped);
        uasset_blueprint_pin_type_desc pt = legacy_pin_type();
        uint8_t* out = NULL;
        size_t out_size = 0U;
        uasset_error error;
        memset(&error, 0, sizeof error);
        CHECK(uasset_blueprint_encode_pin_type(package, &pt, &f, &out, &out_size, &error) ==
              UASSET_OK);
        wire_buf expected;
        memset(&expected, 0, sizeof expected);
        expected.swapped = swapped;
        expected_legacy_pin_type(&expected);
        CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);
        uasset_blueprint_pin_type decoded;
        memset(&decoded, 0, sizeof decoded);
        size_t consumed = 0U;
        CHECK(uasset_blueprint_decode_pin_type(package, out, out_size, &f, &decoded, &consumed,
                                               &error) == UASSET_OK);
        CHECK(consumed == out_size && decoded.container_type == 2U &&
              decoded.pin_is_reference == 1U && decoded.pin_is_const == 0U &&
              decoded.pin_category.data != NULL && decoded.pin_category.length == 3U &&
              memcmp(decoded.pin_category.data, "Cat", 3U) == 0);
        uasset_blueprint_pin_type_release(&decoded);
        uasset_buffer_release(out);

        /* Legacy container flags before AdvancedContainerSupport cannot encode Set. */
        bp_format old_bp = f;
        old_bp.blueprints_object_version = 5;
        uint8_t sentinel = 0x4DU;
        uint8_t* bad_out = &sentinel;
        size_t bad_size = 9U;
        CHECK(uasset_blueprint_encode_pin_type(package, &pt, &old_bp, &bad_out, &bad_size,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(bad_out == &sentinel && bad_size == 9U);

        /* Legacy pin body: pre-31 FString PinName and no SourceIndex. */
        uasset_blueprint_pin_desc pin;
        memset(&pin, 0, sizeof pin);
        pin.struct_size = (uint32_t)sizeof pin;
        pin.owning_node = 0;
        pin.pin_name_text = "PinName";
        pin.pin_name_text_size = 7U;
        pin.pin_tool_tip = "T";
        pin.pin_tool_tip_size = 1U;
        pin.direction = 1U;
        pin.pin_type = pt;
        pin.default_value = "D";
        pin.default_value_size = 1U;
        pin.autogenerated_default_value = "A";
        pin.autogenerated_default_value_size = 1U;
        pin.default_text_value = ftext;
        pin.default_text_value_size = sizeof ftext;
        pin.parent_pin.kind = UASSET_BLUEPRINT_PIN_REF_NULL;
        pin.parent_pin.struct_size = (uint32_t)sizeof(uasset_blueprint_pin_ref);
        pin.reference_pass_through_connection.kind = UASSET_BLUEPRINT_PIN_REF_NULL;
        pin.reference_pass_through_connection.struct_size =
            (uint32_t)sizeof(uasset_blueprint_pin_ref);
        CHECK(uasset_blueprint_encode_pin(package, &pin, &f, &out, &out_size, &error) == UASSET_OK);
        wire_buf expected_pin;
        memset(&expected_pin, 0, sizeof expected_pin);
        expected_pin.swapped = swapped;
        put_i32(&expected_pin, 0);
        put_guid(&expected_pin, 0U, 0U, 0U, 0U);
        put_fstring_raw(&expected_pin, "PinName", 7U);
        put_fstring_raw(&expected_pin, "T", 1U);
        put_u8(&expected_pin, 1U);
        expected_legacy_pin_type(&expected_pin);
        put_fstring_raw(&expected_pin, "D", 1U);
        put_fstring_raw(&expected_pin, "A", 1U);
        put_i32(&expected_pin, 0);
        put_bytes(&expected_pin, ftext, sizeof ftext);
        put_i32(&expected_pin, 0);  /* LinkedTo */
        put_i32(&expected_pin, 0);  /* SubPins */
        put_bool(&expected_pin, 1); /* ParentPin null */
        put_bool(&expected_pin, 1); /* ReferencePassThroughConnection null */
        CHECK(out_size == expected_pin.size &&
              memcmp(out, expected_pin.data, expected_pin.size) == 0);
        uasset_blueprint_pin decoded_pin;
        memset(&decoded_pin, 0, sizeof decoded_pin);
        consumed = 0U;
        CHECK(uasset_blueprint_decode_pin(package, out, out_size, &f, &decoded_pin, &consumed,
                                          &error) == UASSET_OK);
        CHECK(consumed == out_size && decoded_pin.pin_name_is_fname == 0U &&
              decoded_pin.has_source_index == 0U && decoded_pin.pin_name.data != NULL &&
              decoded_pin.pin_name.length == 7U &&
              memcmp(decoded_pin.pin_name.data, "PinName", 7U) == 0);
        uasset_blueprint_pin_release(&decoded_pin);
        uasset_buffer_release(out);
    }

    /* Terminal wrapper field follows the Release >= 32 gate. */
    bp_format t31 = modern_format(0U, 0U);
    t31.release_object_version = 31;
    uasset_blueprint_terminal_type_desc term;
    memset(&term, 0, sizeof term);
    term.category.index = 4;
    term.sub_category.index = 5;
    term.is_const = 1U;
    term.is_uobject_wrapper = 1U;
    uint8_t* out = NULL;
    size_t out_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    /* Rejected because wrapper flag is outside the gate. */
    CHECK(uasset_blueprint_encode_terminal_type(package, &term, &t31, &out, &out_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    term.is_uobject_wrapper = 0U;
    CHECK(uasset_blueprint_encode_terminal_type(package, &term, &t31, &out, &out_size, &error) ==
          UASSET_OK);
    wire_buf expected_terminal;
    memset(&expected_terminal, 0, sizeof expected_terminal);
    put_name(&expected_terminal, 4U, 0);
    put_name(&expected_terminal, 5U, 0);
    put_i32(&expected_terminal, 0);
    put_bool(&expected_terminal, 1);
    put_bool(&expected_terminal, 0);
    CHECK(out_size == expected_terminal.size &&
          memcmp(out, expected_terminal.data, expected_terminal.size) == 0);
    uasset_buffer_release(out);
    bp_format t32 = t31;
    t32.release_object_version = 32;
    term.is_uobject_wrapper = 1U;
    CHECK(uasset_blueprint_encode_terminal_type(package, &term, &t32, &out, &out_size, &error) ==
          UASSET_OK);
    put_bool(&expected_terminal, 1);
    CHECK(out_size == expected_terminal.size &&
          memcmp(out, expected_terminal.data, expected_terminal.size) == 0);
    uasset_buffer_release(out);
    uasset_package_release(package);
}

int main(void) {
    test_pin_vectors();
    test_ref_vectors();
    test_pin_type_vectors();
    test_legacy_pin_vectors();
    return GFailures == 0 ? 0 : 1;
}
