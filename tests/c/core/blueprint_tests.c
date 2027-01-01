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
    N_CAT,
    N_SUBCAT,
    N_TERMCAT,
    N_TERMSUB,
    N_MEMBER,
    N_EXTRA,
    N_COUNT
};

static const char* const GNames[N_COUNT] = {"None",
                                            "/Script/CoreUObject",
                                            "Package",
                                            "Class",
                                            "Object",
                                            "Asset",
                                            "PinCategory",
                                            "PinSubCategory",
                                            "TerminalCategory",
                                            "TerminalSubCategory",
                                            "MemberName",
                                            "Extra"};

static int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #e);                                             \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

typedef struct test_wire {
    uint8_t data[512];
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

static void expected_guid(uint8_t out[16], uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    const uint32_t words[4] = {a, b, c, d};
    for (size_t i = 0; i < 4U; ++i)
        for (size_t j = 0; j < 4U; ++j)
            out[i * 4U + j] = (uint8_t)(words[i] >> (8U * j));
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

static uasset_blueprint_format make_format(int32_t ue4, int32_t blueprints, int32_t framework,
                                           int32_t release, int32_t ue5_release, uint8_t swapped) {
    uasset_blueprint_format format = {0};
    format.struct_size = (uint32_t)sizeof format;
    format.swapped = swapped;
    format.file_version_ue4 = ue4;
    format.blueprints_object_version = blueprints;
    format.framework_object_version = framework;
    format.release_object_version = release;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = ue5_release;
    return format;
}

static void check_string(const uasset_string* value, const char* expected) {
    CHECK(value->data != NULL && value->length == strlen(expected) &&
          strcmp(value->data, expected) == 0);
}

static void check_guid(const uint8_t actual[16], uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    uint8_t expected[16];
    expected_guid(expected, a, b, c, d);
    CHECK(memcmp(actual, expected, 16U) == 0);
}

static void expect_pin_type_fail(const uasset_package* package, const test_wire* wire,
                                 const uasset_blueprint_format* format, uasset_status expected) {
    uasset_blueprint_pin_type sentinel = {0};
    sentinel.struct_size = 0x12345678U;
    sentinel.container_type = 0x5AU;
    sentinel.member_parent_ref = 0x12345678;
    uasset_blueprint_pin_type out = sentinel;
    size_t consumed = 777U;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_pin_type(package, wire->data, wire->size, format, &out, &consumed,
                                           &error) == expected);
    CHECK(error.code == expected && consumed == 777U);
    CHECK(memcmp(&out, &sentinel, sizeof out) == 0);
}

static void expect_pin_ref_fail(const uasset_package* package, const test_wire* wire,
                                const uasset_blueprint_format* format, uasset_status expected) {
    uasset_blueprint_pin_ref sentinel = {0};
    sentinel.struct_size = 0x1234U;
    sentinel.kind = 77U;
    sentinel.owning_node = -42;
    sentinel.pin_id[15] = 0xABU;
    uasset_blueprint_pin_ref out = sentinel;
    size_t consumed = 777U;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_pin_ref(package, wire->data, wire->size, format, &out, &consumed,
                                          &error) == expected);
    CHECK(error.code == expected && consumed == 777U);
    CHECK(memcmp(&out, &sentinel, sizeof out) == 0);
}

static void expect_pin_ref_array_fail(const uasset_package* package, const test_wire* wire,
                                      const uasset_blueprint_format* format,
                                      uasset_status expected) {
    uint8_t storage = 0U;
    uasset_blueprint_pin_ref_list* sentinel = (uasset_blueprint_pin_ref_list*)&storage;
    uasset_blueprint_pin_ref_list* out = sentinel;
    size_t consumed = 777U;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_pin_ref_array(package, wire->data, wire->size, format, &out,
                                                &consumed, &error) == expected);
    CHECK(error.code == expected && consumed == 777U && out == sentinel);
}

static void build_full_pin_type(test_wire* wire) {
    put_name(wire, N_CAT, 0);
    put_name(wire, N_SUBCAT, 3);
    put_i32(wire, -1);
    put_byte(wire, 3U);
    put_name(wire, N_TERMCAT, 0);
    put_name(wire, N_TERMSUB, 1);
    put_i32(wire, 1);
    put_bool(wire, 1); /* terminal const */
    put_bool(wire, 0); /* terminal weak */
    put_bool(wire, 1); /* terminal wrapper */
    put_bool(wire, 1); /* is reference */
    put_bool(wire, 0); /* is weak pointer */
    put_i32(wire, -2);
    put_name(wire, N_MEMBER, 2);
    put_guid(wire, 0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U);
    put_bool(wire, 1); /* is const */
    put_bool(wire, 0); /* is wrapper */
    put_bool(wire, 1); /* single precision */
    put_byte(wire, 0xEEU);
}

static void verify_full_pin_type(const uasset_blueprint_pin_type* out, size_t consumed,
                                 size_t expected_consumed) {
    CHECK(consumed == expected_consumed);
    CHECK(out->struct_size == (uint32_t)sizeof *out);
    check_string(&out->pin_category, "PinCategory");
    check_string(&out->pin_sub_category, "PinSubCategory_3");
    CHECK(out->pin_category_is_fname == 1U);
    CHECK(out->pin_sub_category_object == -1 && out->has_pin_sub_category_object == 1U);
    CHECK(out->container_type == 3U && out->has_terminal_type == 1U);
    check_string(&out->terminal_category, "TerminalCategory");
    check_string(&out->terminal_sub_category, "TerminalSubCategory_1");
    CHECK(out->terminal_sub_category_object == 1 && out->has_terminal_sub_category_object == 1U);
    CHECK(out->terminal_is_const == 1U && out->terminal_is_weak_pointer == 0U &&
          out->terminal_is_uobject_wrapper == 1U);
    CHECK(out->pin_is_reference == 1U && out->pin_is_weak_pointer == 0U);
    CHECK(out->has_member_reference == 1U && out->member_parent_ref == -2);
    CHECK(out->member_name.index == N_MEMBER && out->member_name.number == 2);
    check_guid(out->member_guid, 0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U);
    CHECK(out->pin_is_const == 1U && out->pin_is_uobject_wrapper == 0U &&
          out->pin_is_single_precision == 1U);
}

static void test_full_pin_type(void) {
    uasset_package* package = make_package();
    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        test_wire wire = {0};
        wire.swapped = swapped;
        build_full_pin_type(&wire);
        uasset_blueprint_format format = make_format(522, 10, 31, 32, 36, swapped);
        uasset_blueprint_pin_type out = {0};
        size_t consumed = 0U;
        uasset_error error = {0};
        CHECK(uasset_blueprint_decode_pin_type(package, wire.data, wire.size, &format, &out,
                                               &consumed, &error) == UASSET_OK);
        verify_full_pin_type(&out, consumed, wire.size - 1U);
        uasset_blueprint_pin_type_release(&out);
    }
    uasset_package_release(package);
}

static void test_pre_324_and_minimal(void) {
    uasset_package* package = make_package();
    test_wire empty = {0};
    uasset_blueprint_format format = make_format(323, 10, 31, 32, 36, 0U);
    expect_pin_type_fail(package, &empty, &format, UASSET_ERROR_UNSUPPORTED_OPERATION);

    format = make_format(324, 0, 31, 0, 0, 0U);
    test_wire wire = {0};
    put_name(&wire, N_CAT, 0);
    put_name(&wire, N_SUBCAT, 0);
    put_i32(&wire, 0);
    put_byte(&wire, 0U);
    put_bool(&wire, 0);
    put_bool(&wire, 0);
    put_byte(&wire, 0xAAU);
    uasset_blueprint_pin_type out = {0};
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, wire.data, wire.size, &format, &out, &consumed,
                                           NULL) == UASSET_OK);
    CHECK(consumed == wire.size - 1U && out.has_member_reference == 0U && out.pin_is_const == 0U &&
          out.pin_is_uobject_wrapper == 0U && out.pin_is_single_precision == 0U);
    check_string(&out.pin_category, "PinCategory");
    check_string(&out.pin_sub_category, "PinSubCategory");
    uasset_blueprint_pin_type_release(&out);
    uasset_package_release(package);
}

static void decode_container_case(const uasset_blueprint_format* format, const test_wire* wire,
                                  uint8_t expected_container, uint8_t expected_fname,
                                  uint8_t expected_terminal) {
    uasset_package* package = make_package();
    uasset_blueprint_pin_type out = {0};
    size_t consumed = 0U;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_pin_type(package, wire->data, wire->size, format, &out, &consumed,
                                           &error) == UASSET_OK);
    CHECK(consumed == wire->size && out.container_type == expected_container &&
          out.pin_category_is_fname == expected_fname &&
          out.has_terminal_type == expected_terminal);
    check_string(&out.pin_category, "PinCategory");
    uasset_blueprint_pin_type_release(&out);
    uasset_package_release(package);
}

static void test_container_versions(void) {
    uasset_blueprint_format framework26 = make_format(324, 0, 26, 0, 0, 0U);
    test_wire modern = {0};
    put_fstring(&modern, "PinCategory");
    put_fstring(&modern, "SubCategory");
    put_i32(&modern, 0);
    put_byte(&modern, 1U);
    put_bool(&modern, 0);
    put_bool(&modern, 0);
    decode_container_case(&framework26, &modern, 1U, 0U, 0U);

    uasset_blueprint_format framework30 = make_format(324, 0, 30, 0, 0, 0U);
    test_wire legacy_name = {0};
    put_fstring(&legacy_name, "PinCategory");
    put_fstring(&legacy_name, "SubCategory");
    put_i32(&legacy_name, 0);
    put_byte(&legacy_name, 0U);
    put_bool(&legacy_name, 0);
    put_bool(&legacy_name, 0);
    decode_container_case(&framework30, &legacy_name, 0U, 0U, 0U);

    uasset_blueprint_format framework31 = make_format(324, 0, 31, 0, 0, 0U);
    test_wire fname = {0};
    put_name(&fname, N_CAT, 0);
    put_name(&fname, N_SUBCAT, 0);
    put_i32(&fname, 0);
    put_byte(&fname, 0U);
    put_bool(&fname, 0);
    put_bool(&fname, 0);
    decode_container_case(&framework31, &fname, 0U, 1U, 0U);

    uasset_blueprint_format legacy_map = make_format(324, 6, 25, 0, 0, 0U);
    test_wire map = {0};
    put_fstring(&map, "PinCategory");
    put_fstring(&map, "SubCategory");
    put_i32(&map, 0);
    put_bool(&map, 1); /* bIsMap */
    put_fstring(&map, "TerminalCategory");
    put_fstring(&map, "TerminalSubCategory_1");
    put_i32(&map, 0);
    put_bool(&map, 1); /* terminal const */
    put_bool(&map, 1); /* terminal weak */
    put_bool(&map, 0); /* bIsSet */
    put_bool(&map, 0); /* bIsArray */
    put_bool(&map, 1); /* bIsReference */
    put_bool(&map, 0); /* bIsWeakPointer */
    {
        uasset_package* package = make_package();
        uasset_blueprint_pin_type out = {0};
        size_t consumed = 0U;
        CHECK(uasset_blueprint_decode_pin_type(package, map.data, map.size, &legacy_map, &out,
                                               &consumed, NULL) == UASSET_OK);
        CHECK(consumed == map.size && out.container_type == 3U && out.has_terminal_type == 1U);
        CHECK(out.pin_category_is_fname == 0U);
        check_string(&out.terminal_category, "TerminalCategory");
        check_string(&out.terminal_sub_category, "TerminalSubCategory_1");
        CHECK(out.terminal_is_const == 1U && out.terminal_is_weak_pointer == 1U &&
              out.terminal_is_uobject_wrapper == 0U);
        CHECK(out.pin_is_reference == 1U);
        uasset_blueprint_pin_type_release(&out);
        uasset_package_release(package);
    }

    uasset_blueprint_format legacy_set = make_format(324, 6, 25, 0, 0, 0U);
    test_wire set = {0};
    put_fstring(&set, "PinCategory");
    put_fstring(&set, "SubCategory");
    put_i32(&set, 0);
    put_bool(&set, 0); /* bIsMap */
    put_bool(&set, 1); /* bIsSet */
    put_bool(&set, 0); /* bIsArray */
    put_bool(&set, 0);
    put_bool(&set, 0);
    decode_container_case(&legacy_set, &set, 2U, 0U, 0U);

    uasset_blueprint_format legacy_array = make_format(324, 6, 25, 0, 0, 0U);
    test_wire array = {0};
    put_fstring(&array, "PinCategory");
    put_fstring(&array, "SubCategory");
    put_i32(&array, 0);
    put_bool(&array, 0); /* bIsMap */
    put_bool(&array, 0); /* bIsSet */
    put_bool(&array, 1); /* bIsArray */
    put_bool(&array, 0);
    put_bool(&array, 0);
    decode_container_case(&legacy_array, &array, 1U, 0U, 0U);

    uasset_blueprint_format pre_advanced = make_format(324, 5, 25, 0, 0, 0U);
    test_wire plain_array = {0};
    put_fstring(&plain_array, "PinCategory");
    put_fstring(&plain_array, "SubCategory");
    put_i32(&plain_array, 0);
    put_bool(&plain_array, 1); /* bIsArray only */
    put_bool(&plain_array, 0);
    put_bool(&plain_array, 0);
    decode_container_case(&pre_advanced, &plain_array, 1U, 0U, 0U);
}

static void put_modern_prefix(test_wire* wire) {
    put_name(wire, N_CAT, 0);
    put_name(wire, N_SUBCAT, 0);
    put_i32(wire, 0);
    put_byte(wire, 0U);
    put_bool(wire, 0);
    put_bool(wire, 0);
}

static void put_member_ref(test_wire* wire, int32_t parent, uint32_t name, int32_t number,
                           uint32_t guid_seed) {
    put_i32(wire, parent);
    put_name(wire, name, number);
    put_guid(wire, guid_seed, guid_seed + 1U, guid_seed + 2U, guid_seed + 3U);
}

static void test_field_gates(void) {
    uasset_package* package = make_package();

    uasset_blueprint_format member_only = make_format(355, 0, 31, 0, 0, 0U);
    test_wire member = {0};
    put_modern_prefix(&member);
    put_member_ref(&member, 0, N_MEMBER, 1, 10U);
    uasset_blueprint_pin_type out = {0};
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, member.data, member.size, &member_only, &out,
                                           &consumed, NULL) == UASSET_OK);
    CHECK(consumed == member.size && out.has_member_reference == 1U && out.member_parent_ref == 0 &&
          out.member_name.index == N_MEMBER && out.member_name.number == 1 &&
          out.pin_is_const == 0U);
    check_guid(out.member_guid, 10U, 11U, 12U, 13U);
    uasset_blueprint_pin_type_release(&out);

    uasset_blueprint_format before_member = make_format(354, 0, 31, 0, 0, 0U);
    test_wire absent_member = {0};
    put_modern_prefix(&absent_member);
    put_byte(&absent_member, 0xAAU);
    out = (uasset_blueprint_pin_type){0};
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, absent_member.data, absent_member.size,
                                           &before_member, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == absent_member.size - 1U && out.has_member_reference == 0U);
    uasset_blueprint_pin_type_release(&out);

    uasset_blueprint_format const_format = make_format(456, 0, 31, 0, 0, 0U);
    test_wire const_wire = {0};
    put_modern_prefix(&const_wire);
    put_member_ref(&const_wire, 0, N_MEMBER, 0, 20U);
    put_bool(&const_wire, 1);
    out = (uasset_blueprint_pin_type){0};
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, const_wire.data, const_wire.size, &const_format,
                                           &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == const_wire.size && out.pin_is_const == 1U &&
          out.pin_is_uobject_wrapper == 0U);
    uasset_blueprint_pin_type_release(&out);

    uasset_blueprint_format wrapper_format = make_format(456, 0, 31, 32, 0, 0U);
    test_wire wrapper_wire = {0};
    put_modern_prefix(&wrapper_wire);
    put_member_ref(&wrapper_wire, 0, N_MEMBER, 0, 30U);
    put_bool(&wrapper_wire, 0); /* const */
    put_bool(&wrapper_wire, 1); /* wrapper */
    out = (uasset_blueprint_pin_type){0};
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, wrapper_wire.data, wrapper_wire.size,
                                           &wrapper_format, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == wrapper_wire.size && out.pin_is_const == 0U &&
          out.pin_is_uobject_wrapper == 1U && out.pin_is_single_precision == 0U);
    uasset_blueprint_pin_type_release(&out);

    uasset_blueprint_format before_wrapper = make_format(324, 0, 31, 31, 0, 0U);
    test_wire no_wrapper = {0};
    put_modern_prefix(&no_wrapper);
    put_byte(&no_wrapper, 0xBBU);
    out = (uasset_blueprint_pin_type){0};
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, no_wrapper.data, no_wrapper.size,
                                           &before_wrapper, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == no_wrapper.size - 1U && out.pin_is_uobject_wrapper == 0U);
    uasset_blueprint_pin_type_release(&out);

    uasset_blueprint_format precision_format = make_format(324, 0, 31, 0, 36, 0U);
    test_wire precision_wire = {0};
    put_modern_prefix(&precision_wire);
    put_bool(&precision_wire, 1);
    out = (uasset_blueprint_pin_type){0};
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, precision_wire.data, precision_wire.size,
                                           &precision_format, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == precision_wire.size && out.pin_is_single_precision == 1U);
    uasset_blueprint_pin_type_release(&out);

    uasset_package_release(package);
}

static void test_pin_refs(void) {
    uasset_package* package = make_package();
    uasset_blueprint_format format = make_format(522, 10, 31, 32, 36, 0U);

    test_wire null_wire = {0};
    put_bool(&null_wire, 1);
    put_byte(&null_wire, 0xAAU);
    uasset_blueprint_pin_ref out = {0};
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_ref(package, null_wire.data, null_wire.size, &format, &out,
                                          &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 4U && out.struct_size == (uint32_t)sizeof out &&
          out.kind == UASSET_BLUEPRINT_PIN_REF_NULL && out.owning_node == 0);
    uint8_t zero[16] = {0};
    CHECK(memcmp(out.pin_id, zero, 16U) == 0);

    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        test_wire record = {0};
        record.swapped = swapped;
        put_bool(&record, 0);
        put_i32(&record, -1);
        put_guid(&record, 0xA1B2C3D4U, 0x10203040U, 0x50607080U, 0x90A0B0C0U);
        put_byte(&record, 0xBBU);
        format = make_format(522, 10, 31, 32, 36, swapped);
        out = (uasset_blueprint_pin_ref){0};
        consumed = 0U;
        CHECK(uasset_blueprint_decode_pin_ref(package, record.data, record.size, &format, &out,
                                              &consumed, NULL) == UASSET_OK);
        CHECK(consumed == 24U && out.kind == UASSET_BLUEPRINT_PIN_REF_RECORD &&
              out.owning_node == -1);
        check_guid(out.pin_id, 0xA1B2C3D4U, 0x10203040U, 0x50607080U, 0x90A0B0C0U);
    }

    format = make_format(522, 10, 31, 32, 36, 0U);
    test_wire bad_bool = {0};
    put_bool(&bad_bool, 2);
    expect_pin_ref_fail(package, &bad_bool, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire bad_index = {0};
    put_bool(&bad_index, 0);
    put_i32(&bad_index, 2);
    expect_pin_ref_fail(package, &bad_index, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire truncated = {0};
    put_bool(&truncated, 0);
    put_i32(&truncated, 1);
    put_byte(&truncated, 0U);
    expect_pin_ref_fail(package, &truncated, &format, UASSET_ERROR_MALFORMED_PROPERTY);
    uasset_package_release(package);
}

static void test_pin_ref_arrays(void) {
    uasset_package* package = make_package();
    uasset_blueprint_format format = make_format(522, 10, 31, 32, 36, 0U);

    test_wire empty = {0};
    put_i32(&empty, 0);
    uasset_blueprint_pin_ref_list* list = NULL;
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_ref_array(package, empty.data, empty.size, &format, &list,
                                                &consumed, NULL) == UASSET_OK);
    CHECK(list != NULL && uasset_blueprint_pin_ref_list_count(list) == 0U && consumed == 4U);
    uasset_blueprint_pin_ref_list_release(list);

    test_wire wire = {0};
    put_i32(&wire, 3);
    put_bool(&wire, 1); /* null entry */
    put_bool(&wire, 0);
    put_i32(&wire, -1);
    put_guid(&wire, 1U, 2U, 3U, 4U);
    put_bool(&wire, 0);
    put_i32(&wire, 1);
    put_guid(&wire, 5U, 6U, 7U, 8U);
    put_byte(&wire, 0xCCU);
    list = NULL;
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_ref_array(package, wire.data, wire.size, &format, &list,
                                                &consumed, NULL) == UASSET_OK);
    CHECK(list != NULL && uasset_blueprint_pin_ref_list_count(list) == 3U &&
          consumed == wire.size - 1U);
    uasset_blueprint_pin_ref entry = {0};
    CHECK(uasset_blueprint_pin_ref_list_get(list, 0U, &entry, NULL) == UASSET_OK);
    CHECK(entry.kind == UASSET_BLUEPRINT_PIN_REF_NULL && entry.owning_node == 0);
    CHECK(uasset_blueprint_pin_ref_list_get(list, 1U, &entry, NULL) == UASSET_OK);
    CHECK(entry.kind == UASSET_BLUEPRINT_PIN_REF_RECORD && entry.owning_node == -1);
    check_guid(entry.pin_id, 1U, 2U, 3U, 4U);
    CHECK(uasset_blueprint_pin_ref_list_get(list, 2U, &entry, NULL) == UASSET_OK);
    CHECK(entry.kind == UASSET_BLUEPRINT_PIN_REF_RECORD && entry.owning_node == 1);
    check_guid(entry.pin_id, 5U, 6U, 7U, 8U);
    uasset_blueprint_pin_ref sentinel = entry;
    sentinel.owning_node = 999;
    uasset_blueprint_pin_ref out = sentinel;
    CHECK(uasset_blueprint_pin_ref_list_get(list, 3U, &out, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &sentinel, sizeof out) == 0);
    uasset_blueprint_pin_ref_list_release(list);

    test_wire swapped_wire = {0};
    swapped_wire.swapped = 1U;
    put_i32(&swapped_wire, 2);
    put_bool(&swapped_wire, 1);
    put_bool(&swapped_wire, 0);
    put_i32(&swapped_wire, -2);
    put_guid(&swapped_wire, 9U, 10U, 11U, 12U);
    format.swapped = 1U;
    list = NULL;
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_ref_array(package, swapped_wire.data, swapped_wire.size,
                                                &format, &list, &consumed, NULL) == UASSET_OK);
    CHECK(list != NULL && uasset_blueprint_pin_ref_list_count(list) == 2U &&
          consumed == swapped_wire.size);
    CHECK(uasset_blueprint_pin_ref_list_get(list, 1U, &entry, NULL) == UASSET_OK);
    CHECK(entry.owning_node == -2);
    check_guid(entry.pin_id, 9U, 10U, 11U, 12U);
    uasset_blueprint_pin_ref_list_release(list);
    format.swapped = 0U;

    test_wire negative = {0};
    put_i32(&negative, -1);
    expect_pin_ref_array_fail(package, &negative, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire too_many_entries = {0};
    put_i32(&too_many_entries, 2);
    put_bool(&too_many_entries, 1);
    expect_pin_ref_array_fail(package, &too_many_entries, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire over_cap = {0};
    put_i32(&over_cap, 65537);
    expect_pin_ref_array_fail(package, &over_cap, &format, UASSET_ERROR_UNSUPPORTED_OPERATION);

    test_wire truncated = {0};
    put_i32(&truncated, 1);
    put_bool(&truncated, 0);
    put_i32(&truncated, 1);
    expect_pin_ref_array_fail(package, &truncated, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire bad_bool = {0};
    put_i32(&bad_bool, 1);
    put_bool(&bad_bool, 3);
    expect_pin_ref_array_fail(package, &bad_bool, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    uasset_package_release(package);
}

static void test_pin_type_rejections(void) {
    uasset_package* package = make_package();
    uasset_blueprint_format format = make_format(522, 10, 31, 32, 36, 0U);

    test_wire unknown_name = {0};
    put_name(&unknown_name, 999, 0);
    put_name(&unknown_name, N_SUBCAT, 0);
    put_i32(&unknown_name, 0);
    put_byte(&unknown_name, 0U);
    put_bool(&unknown_name, 0);
    put_bool(&unknown_name, 0);
    put_member_ref(&unknown_name, 0, N_MEMBER, 0, 1U);
    put_bool(&unknown_name, 0);
    put_bool(&unknown_name, 0);
    put_bool(&unknown_name, 0);
    expect_pin_type_fail(package, &unknown_name, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire bad_object = {0};
    put_name(&bad_object, N_CAT, 0);
    put_name(&bad_object, N_SUBCAT, 0);
    put_i32(&bad_object, 2);
    expect_pin_type_fail(package, &bad_object, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire bad_member_parent = {0};
    put_modern_prefix(&bad_member_parent);
    put_member_ref(&bad_member_parent, -3, N_MEMBER, 0, 1U);
    expect_pin_type_fail(package, &bad_member_parent, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire bad_bool = {0};
    put_name(&bad_bool, N_CAT, 0);
    put_name(&bad_bool, N_SUBCAT, 0);
    put_i32(&bad_bool, 0);
    put_byte(&bad_bool, 0U);
    put_bool(&bad_bool, 2);
    put_bool(&bad_bool, 0);
    expect_pin_type_fail(package, &bad_bool, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    uasset_blueprint_format framework26 = make_format(522, 10, 26, 0, 0, 0U);
    test_wire bad_container = {0};
    put_fstring(&bad_container, "PinCategory");
    put_fstring(&bad_container, "SubCategory");
    put_i32(&bad_container, 0);
    put_byte(&bad_container, 4U);
    put_bool(&bad_container, 0);
    put_bool(&bad_container, 0);
    expect_pin_type_fail(package, &bad_container, &framework26, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire bad_terminal_name = {0};
    put_fstring(&bad_terminal_name, "PinCategory");
    put_fstring(&bad_terminal_name, "SubCategory");
    put_i32(&bad_terminal_name, 0);
    put_byte(&bad_terminal_name, 3U);
    put_name(&bad_terminal_name, 999, 0);
    expect_pin_type_fail(package, &bad_terminal_name, &framework26,
                         UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire full = {0};
    build_full_pin_type(&full);
    full.size -= 5U; /* drop the sentinel and the single-precision bool */
    expect_pin_type_fail(package, &full, &format, UASSET_ERROR_MALFORMED_PROPERTY);

    test_wire pre_324 = {0};
    uasset_blueprint_format old_format = make_format(323, 10, 31, 32, 36, 0U);
    expect_pin_type_fail(package, &pre_324, &old_format, UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_package_release(package);
}

static void test_args_and_release(void) {
    uasset_package* package = make_package();
    uasset_blueprint_format format = make_format(324, 0, 31, 0, 0, 0U);
    test_wire minimal = {0};
    put_modern_prefix(&minimal);
    uasset_blueprint_pin_type out = {0};
    size_t consumed = 0U;
    uasset_error error = {0};

    CHECK(uasset_blueprint_decode_pin_type(NULL, minimal.data, minimal.size, &format, &out,
                                           &consumed, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_type(package, NULL, 0U, &format, &out, &consumed, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_type(package, minimal.data, minimal.size, NULL, &out,
                                           &consumed, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_type(package, minimal.data, minimal.size, &format, NULL,
                                           &consumed, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_type(package, minimal.data, minimal.size, &format, &out, NULL,
                                           &error) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_blueprint_format bad = format;
    bad.struct_size = 4U;
    CHECK(uasset_blueprint_decode_pin_type(package, minimal.data, minimal.size, &bad, &out,
                                           &consumed, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    bad = format;
    bad.swapped = 2U;
    CHECK(uasset_blueprint_decode_pin_type(package, minimal.data, minimal.size, &bad, &out,
                                           &consumed, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    bad = format;
    bad.struct_size = 0U;
    CHECK(uasset_blueprint_decode_pin_type(package, minimal.data, minimal.size, &bad, &out,
                                           &consumed, &error) == UASSET_OK);
    CHECK(consumed == minimal.size && out.struct_size == (uint32_t)sizeof out);

    check_string(&out.pin_category, "PinCategory");
    uasset_string_release(&out.pin_category);
    CHECK(out.pin_category.data == NULL && out.pin_category.length == 0U);
    uasset_blueprint_pin_type_release(&out);
    CHECK(out.struct_size == 0U && out.pin_sub_category.data == NULL &&
          out.terminal_category.data == NULL && out.terminal_sub_category.data == NULL);
    uasset_blueprint_pin_type_release(&out);
    uasset_blueprint_pin_type_release(NULL);

    test_wire null_ref = {0};
    put_bool(&null_ref, 1);
    uasset_blueprint_pin_ref ref = {0};
    CHECK(uasset_blueprint_decode_pin_ref(NULL, null_ref.data, null_ref.size, &format, &ref,
                                          &consumed, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_ref(package, NULL, 0U, &format, &ref, &consumed, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_ref(package, null_ref.data, null_ref.size, NULL, &ref,
                                          &consumed, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_ref(package, null_ref.data, null_ref.size, &format, NULL,
                                          &consumed, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_ref(package, null_ref.data, null_ref.size, &format, &ref,
                                          NULL, &error) == UASSET_ERROR_INVALID_ARGUMENT);

    test_wire empty_array = {0};
    put_i32(&empty_array, 0);
    uasset_blueprint_pin_ref_list* list = NULL;
    CHECK(uasset_blueprint_decode_pin_ref_array(NULL, empty_array.data, empty_array.size, &format,
                                                &list, &consumed,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_ref_array(package, NULL, 0U, &format, &list, &consumed,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_ref_array(package, empty_array.data, empty_array.size, NULL,
                                                &list, &consumed,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_ref_array(package, empty_array.data, empty_array.size,
                                                &format, NULL, &consumed,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_pin_ref_array(package, empty_array.data, empty_array.size,
                                                &format, &list, NULL,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_pin_ref_list_count(NULL) == 0U);
    CHECK(uasset_blueprint_pin_ref_list_get(NULL, 0U, &ref, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_pin_ref_list_get(NULL, 0U, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_blueprint_pin_ref_list_release(NULL);
    uasset_package_release(package);
}

int main(void) {
    test_full_pin_type();
    test_pre_324_and_minimal();
    test_container_versions();
    test_field_gates();
    test_pin_refs();
    test_pin_ref_arrays();
    test_pin_type_rejections();
    test_args_and_release();
    return GFailures != 0 ? 1 : 0;
}
