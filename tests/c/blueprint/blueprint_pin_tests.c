// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <stdio.h>
#include <string.h>

enum {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_PINNAME,
    N_CAT,
    N_SUBCAT,
    N_MEMBER,
    N_EXTRA,
    N_COUNT
};

static const char* const GNames[N_COUNT] = {
    "None",         "/Script/CoreUObject", "Package",        "Class",      "Object", "Asset",
    "PinNameValue", "PinCategory",         "PinSubCategory", "MemberName", "Extra"};

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "%d: %s\n", __LINE__, #expression);                                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

typedef struct test_wire {
    uint8_t data[1024];
    size_t size;
    uint8_t swapped;
} test_wire;

static void put_byte(test_wire* w, uint8_t value) {
    if (w->size >= sizeof w->data) {
        CHECK(0);
        return;
    }
    w->data[w->size++] = value;
}

static void put_word(test_wire* w, uint32_t word) {
    for (uint32_t i = 0; i < 4U; ++i) {
        const uint32_t shift = w->swapped ? (8U * (3U - i)) : (8U * i);
        put_byte(w, (uint8_t)(word >> shift));
    }
}

static void put_i32(test_wire* w, int32_t value) {
    put_word(w, (uint32_t)value);
}

static void put_name(test_wire* w, uint32_t index, int32_t number) {
    put_i32(w, (int32_t)index);
    put_i32(w, number);
}

static void put_bool(test_wire* w, uint32_t value) {
    put_word(w, value);
}

static void put_fstring(test_wire* w, const char* text) {
    const size_t length = strlen(text);
    put_i32(w, (int32_t)(length + 1U));
    for (size_t i = 0; i < length; ++i)
        put_byte(w, (uint8_t)text[i]);
    put_byte(w, 0U);
}

static void put_guid(test_wire* w, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    put_word(w, a);
    put_word(w, b);
    put_word(w, c);
    put_word(w, d);
}

static void put_ftext_none(test_wire* w) {
    put_word(w, 0U);
    put_byte(w, 0xFFU);
}

static uasset_package* make_package(void) {
    uasset_error error = {0};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL)
        return NULL;
    uint32_t index = 0U;
    for (uint32_t i = 0U; i < N_COUNT; ++i) {
        CHECK(uasset_package_add_name(package, GNames[i], &index, &error) == UASSET_OK &&
              index == i);
    }
    uasset_import_info import = {0};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(package, &import, &index, &error) == UASSET_OK && index == 0U);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(package, &import, &index, &error) == UASSET_OK && index == 1U);
    static const uint8_t payload[1] = {0U};
    uasset_export_info export_info = {0};
    export_info.class_index = -2;
    export_info.object_name.index = N_ASSET;
    export_info.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package, &export_info, payload, sizeof payload, &index,
                                    &error) == UASSET_OK &&
          index == 0U);
    return package;
}

static uasset_blueprint_format make_format(uint8_t swapped, uint8_t editor_data) {
    uasset_blueprint_format format = {0};
    format.struct_size = (uint32_t)sizeof format;
    format.swapped = swapped;
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 31;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = editor_data;
    return format;
}

static void put_pin_type(test_wire* w) {
    put_name(w, N_CAT, 0);
    put_name(w, N_SUBCAT, 0);
    put_i32(w, 0);
    put_byte(w, 0U);
    put_bool(w, 0U);
    put_bool(w, 0U);
    put_i32(w, 0);
    put_name(w, N_MEMBER, 0);
    put_guid(w, 0U, 0U, 0U, 0U);
    put_bool(w, 0U);
    put_bool(w, 0U);
    put_bool(w, 0U);
}

static void put_pin_body_guid(test_wire* w, uint32_t editor_data, uint32_t guid_a, uint32_t guid_b,
                              uint32_t guid_c, uint32_t guid_d, uint32_t flags) {
    put_i32(w, -1);
    put_guid(w, guid_a, guid_b, guid_c, guid_d);
    put_name(w, N_PINNAME, 0);
    if (editor_data != 0U)
        put_ftext_none(w);
    put_i32(w, 7);
    put_fstring(w, "Tip");
    put_byte(w, 1U);
    put_pin_type(w);
    put_fstring(w, "Default");
    put_fstring(w, "Auto");
    put_i32(w, 0);
    put_ftext_none(w);
    put_i32(w, 1);
    put_bool(w, 0U);
    put_i32(w, -1);
    put_guid(w, 0xA1U, 0xA2U, 0xA3U, 0xA4U);
    put_i32(w, 0);
    put_bool(w, 1U);
    put_bool(w, 1U);
    if (editor_data != 0U) {
        put_guid(w, 0xB1U, 0xB2U, 0xB3U, 0xB4U);
        put_word(w, flags);
    }
}

static void put_pin_body(test_wire* w, uint32_t editor_data) {
    put_pin_body_guid(w, editor_data, 0x11U, 0x22U, 0x33U, 0x44U, 0xA5U);
}

static void check_string(const uasset_string* value, const char* expected) {
    CHECK(value->data != NULL && value->length == strlen(expected) &&
          strcmp(value->data, expected) == 0);
}

static void check_guid(const uint8_t actual[16], uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    const uint32_t words[4] = {a, b, c, d};
    for (size_t i = 0; i < 4U; ++i) {
        for (size_t j = 0; j < 4U; ++j) {
            CHECK(actual[i * 4U + j] == (uint8_t)(words[i] >> (8U * j)));
        }
    }
}

static void test_pin_body(uint8_t swapped, uint32_t editor_data) {
    uasset_package* package = make_package();
    uasset_blueprint_format format = make_format(swapped, (uint8_t)editor_data);
    test_wire wire = {0};
    wire.swapped = swapped;
    put_pin_body(&wire, editor_data);
    uasset_blueprint_pin out = {0};
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin(package, wire.data, wire.size, &format, &out, &consumed,
                                      NULL) == UASSET_OK);
    CHECK(consumed == wire.size && out.struct_size == (uint32_t)sizeof out && out.is_null == 0U);
    CHECK(out.owning_node == -1);
    check_guid(out.pin_id, 0x11U, 0x22U, 0x33U, 0x44U);
    CHECK(out.pin_name_is_fname == 1U && out.pin_name_ref.index == N_PINNAME &&
          out.pin_name_ref.number == 0);
    check_string(&out.pin_name, "PinNameValue");
    CHECK(out.has_friendly_name == (uint8_t)editor_data);
    if (editor_data != 0U) {
        CHECK(out.friendly_name.present == 1U && out.friendly_name.flags == 0U &&
              out.friendly_name.history == -1 && out.friendly_name.size == 5U);
    }
    CHECK(out.has_source_index == 1U && out.source_index == 7);
    check_string(&out.pin_tool_tip, "Tip");
    CHECK(out.direction == 1U);
    CHECK(out.pin_type.struct_size == (uint32_t)sizeof out.pin_type &&
          out.pin_type.pin_category_is_fname == 1U && out.pin_type.container_type == 0U);
    check_string(&out.pin_type.pin_category, "PinCategory");
    check_string(&out.pin_type.pin_sub_category, "PinSubCategory");
    check_string(&out.default_value, "Default");
    check_string(&out.autogenerated_default_value, "Auto");
    CHECK(out.default_object == 0 && out.has_default_object == 0U);
    CHECK(out.default_text_value.present == 1U && out.default_text_value.history == -1 &&
          out.default_text_value.size == 5U);
    CHECK(out.linked_to != NULL && uasset_blueprint_pin_ref_list_count(out.linked_to) == 1U);
    uasset_blueprint_pin_ref link = {0};
    CHECK(uasset_blueprint_pin_ref_list_get(out.linked_to, 0U, &link, NULL) == UASSET_OK);
    CHECK(link.kind == UASSET_BLUEPRINT_PIN_REF_RECORD && link.owning_node == -1);
    check_guid(link.pin_id, 0xA1U, 0xA2U, 0xA3U, 0xA4U);
    CHECK(out.sub_pins != NULL && uasset_blueprint_pin_ref_list_count(out.sub_pins) == 0U);
    CHECK(out.parent_pin.kind == UASSET_BLUEPRINT_PIN_REF_NULL);
    CHECK(out.reference_pass_through_connection.kind == UASSET_BLUEPRINT_PIN_REF_NULL);
    CHECK(out.has_persistent_guid == (uint8_t)editor_data);
    if (editor_data != 0U) {
        check_guid(out.persistent_guid, 0xB1U, 0xB2U, 0xB3U, 0xB4U);
        CHECK(out.has_flags == 1U && out.flags == 0xA5U);
        CHECK(out.is_hidden == 1U && out.is_not_connectable == 0U &&
              out.is_default_value_read_only == 1U && out.is_default_value_ignored == 0U &&
              out.is_advanced_view == 0U && out.is_orphaned_pin == 1U &&
              out.has_snapped_child == 0U && out.has_snapped_parent == 1U);
    } else {
        CHECK(out.has_flags == 0U && out.flags == 0U && out.is_hidden == 0U &&
              out.is_not_connectable == 0U && out.is_default_value_read_only == 0U &&
              out.is_default_value_ignored == 0U && out.is_advanced_view == 0U &&
              out.is_orphaned_pin == 0U && out.has_snapped_child == 0U &&
              out.has_snapped_parent == 0U);
    }
    uasset_blueprint_pin_release(&out);
    CHECK(out.pin_name.data == NULL && out.linked_to == NULL && out.struct_size == 0U);
    uasset_blueprint_pin_release(NULL);
    uasset_package_release(package);
}

static void test_pin_array(void) {
    uasset_package* package = make_package();
    uasset_blueprint_format format = make_format(0U, 0U);
    test_wire wire = {0};
    put_i32(&wire, 2);
    put_bool(&wire, 1U);
    put_bool(&wire, 0U);
    put_i32(&wire, -1);
    put_guid(&wire, 0xC1U, 0xC2U, 0xC3U, 0xC4U);
    put_pin_body_guid(&wire, 0U, 0xC1U, 0xC2U, 0xC3U, 0xC4U, 0U);
    uasset_blueprint_pin_list* list = NULL;
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_array(package, wire.data, wire.size, &format, &list,
                                            &consumed, NULL) == UASSET_OK);
    CHECK(list != NULL && consumed == wire.size && uasset_blueprint_pin_list_count(list) == 2U);
    const uasset_blueprint_pin* first = uasset_blueprint_pin_list_get(list, 0U);
    CHECK(first != NULL && first->is_null == 1U && first->struct_size == (uint32_t)sizeof *first);
    const uasset_blueprint_pin* second = uasset_blueprint_pin_list_get(list, 1U);
    CHECK(second != NULL && second->is_null == 0U && second->owning_node == -1);
    check_guid(second->pin_id, 0xC1U, 0xC2U, 0xC3U, 0xC4U);
    CHECK(uasset_blueprint_pin_list_get(list, 2U) == NULL);
    CHECK(uasset_blueprint_pin_list_get(NULL, 0U) == NULL);
    CHECK(uasset_blueprint_pin_list_count(NULL) == 0U);
    uasset_blueprint_pin_list_release(list);
    uasset_blueprint_pin_list_release(NULL);
    uasset_package_release(package);
}

static void test_pin_flag_bits(void) {
    uasset_package* package = make_package();
    uasset_blueprint_format format = make_format(0U, 1U);
    test_wire wire = {0};
    put_pin_body_guid(&wire, 1U, 0x11U, 0x22U, 0x33U, 0x44U, 0x7FFU);
    uasset_blueprint_pin out = {0};
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin(package, wire.data, wire.size, &format, &out, &consumed,
                                      NULL) == UASSET_OK);
    CHECK(consumed == wire.size && out.has_flags == 1U && out.flags == 0x7FFU);
    CHECK(out.is_hidden == 1U && out.is_not_connectable == 1U &&
          out.is_default_value_read_only == 1U && out.is_default_value_ignored == 1U &&
          out.is_advanced_view == 1U && out.is_orphaned_pin == 1U && out.has_snapped_child == 1U &&
          out.has_snapped_parent == 1U);
    uasset_blueprint_pin_release(&out);

    wire.size = 0U;
    put_pin_body_guid(&wire, 1U, 0x11U, 0x22U, 0x33U, 0x44U, 0U);
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin(package, wire.data, wire.size, &format, &out, &consumed,
                                      NULL) == UASSET_OK);
    CHECK(consumed == wire.size && out.has_flags == 1U && out.flags == 0U && out.is_hidden == 0U &&
          out.is_not_connectable == 0U && out.is_default_value_read_only == 0U &&
          out.is_default_value_ignored == 0U && out.is_advanced_view == 0U &&
          out.is_orphaned_pin == 0U && out.has_snapped_child == 0U && out.has_snapped_parent == 0U);
    uasset_blueprint_pin_release(&out);
    uasset_package_release(package);
}

static void test_pin_rejections(void) {
    uasset_package* package = make_package();
    uasset_blueprint_format format = make_format(0U, 0U);

    test_wire body = {0};
    put_pin_body(&body, 0U);
    uasset_blueprint_pin out = {0};
    size_t consumed = 99U;
    uasset_blueprint_format pre_324 = format;
    pre_324.file_version_ue4 = 323;
    CHECK(uasset_blueprint_decode_pin(package, body.data, body.size, &pre_324, &out, &consumed,
                                      NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(consumed == 99U && out.struct_size == 0U);

    uasset_blueprint_format bad_editor = format;
    bad_editor.has_editor_only_data = 2U;
    CHECK(uasset_blueprint_decode_pin(package, body.data, body.size, &bad_editor, &out, &consumed,
                                      NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin(NULL, body.data, body.size, &format, &out, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin(package, NULL, 0U, &format, &out, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin(package, body.data, body.size, NULL, &out, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin(package, body.data, body.size, &format, NULL, &consumed,
                                      NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin(package, body.data, body.size, &format, &out, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin(package, body.data, body.size - 1U, &format, &out, &consumed,
                                      NULL) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(consumed == 99U && out.struct_size == 0U);

    test_wire bad_index = {0};
    put_i32(&bad_index, 2);
    put_guid(&bad_index, 1U, 2U, 3U, 4U);
    CHECK(uasset_blueprint_decode_pin(package, bad_index.data, bad_index.size, &format, &out,
                                      &consumed, NULL) == UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire mismatch = {0};
    put_i32(&mismatch, 1);
    put_bool(&mismatch, 0U);
    put_i32(&mismatch, -1);
    put_guid(&mismatch, 1U, 2U, 3U, 4U);
    put_pin_body(&mismatch, 0U);
    uasset_blueprint_pin_list* list = NULL;
    consumed = 99U;
    CHECK(uasset_blueprint_decode_pin_array(package, mismatch.data, mismatch.size, &format, &list,
                                            &consumed, NULL) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(list == NULL && consumed == 99U);

    test_wire bad_count = {0};
    put_i32(&bad_count, -1);
    CHECK(uasset_blueprint_decode_pin_array(package, bad_count.data, bad_count.size, &format, &list,
                                            &consumed, NULL) == UASSET_ERROR_MALFORMED_PROPERTY);
    test_wire over_cap = {0};
    put_i32(&over_cap, 65537);
    CHECK(uasset_blueprint_decode_pin_array(package, over_cap.data, over_cap.size, &format, &list,
                                            &consumed, NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);

    test_wire empty = {0};
    put_i32(&empty, 0);
    CHECK(uasset_blueprint_decode_pin_array(package, empty.data, empty.size, &format, &list,
                                            &consumed, NULL) == UASSET_OK);
    CHECK(list != NULL && uasset_blueprint_pin_list_count(list) == 0U && consumed == 4U);
    uasset_blueprint_pin_list_release(list);
    uasset_package_release(package);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_pin_body(0U, 0U);
    test_pin_body(1U, 0U);
    test_pin_body(0U, 1U);
    test_pin_body(1U, 1U);
    test_pin_array();
    test_pin_flag_bits();
    test_pin_rejections();
    return GFailures == 0 ? 0 : 1;
}
