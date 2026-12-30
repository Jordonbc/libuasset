// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/transaction.h>
#include <libuasset/advanced/property/property_mutation.h>

#include <stdio.h>
#include <string.h>

#include "support/property/property_mutation_fixture.h"

static int GFailures;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void put_i32_value(pm_wire* wire, int32_t value, int swapped) {
    pm_i32(wire, value, swapped);
}

static void put_fstring_value(pm_wire* wire, const char* text, int swapped) {
    pm_fstring(wire, text, swapped);
}

static pm_wire build_outer_body(int swapped) {
    pm_wire body;
    pm_wire label;
    memset(&body, 0, sizeof(body));
    memset(&label, 0, sizeof(label));
    const pm_type bool_nodes[] = {{PM_N_BOOL_PROPERTY, 0U}};
    const pm_type str_nodes[] = {{PM_N_STR_PROPERTY, 0U}};
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    pm_tag(&body, PM_N_FLAG, bool_nodes, 1U, 0x10U, 0, NULL, NULL, 0U, swapped);
    put_fstring_value(&label, "abc", swapped);
    pm_tag(&body, PM_N_LABEL, str_nodes, 1U, 0U, 0, NULL, label.bytes, label.pos, swapped);
    put_i32_value(&label, 5, swapped);
    pm_tag(&body, PM_N_COUNT, int_nodes, 1U, 0U, 0, NULL, label.bytes + label.pos - 4U, 4U,
           swapped);
    pm_terminator(&body, swapped);
    return body;
}

static pm_wire build_base_stream(int swapped, int optional_present) {
    pm_wire stream;
    pm_wire body_wire;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_wire body = build_outer_body(swapped);
    const pm_type struct_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_STRUCT_PROPERTY, 0U}};
    const pm_type array_nodes[] = {{PM_N_ARRAY_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type set_nodes[] = {{PM_N_SET_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type map_nodes[] = {
        {PM_N_MAP_PROPERTY, 2U}, {PM_N_INT_PROPERTY, 0U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type optional_nodes[] = {{PM_N_OPTIONAL_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type byte_nodes[] = {{PM_N_BYTE_PROPERTY, 0U}};
    const pm_type enum_byte_nodes[] = {{PM_N_BYTE_PROPERTY, 1U}, {PM_N_ENUM_PATH, 0U}};
    (void)body_wire;
    pm_tag(&stream, PM_N_OUTER, struct_nodes, 2U, 0U, 0, NULL, body.bytes, body.pos, swapped);
    value.pos = 0U;
    put_i32_value(&value, 2, swapped);
    put_i32_value(&value, 10, swapped);
    put_i32_value(&value, 20, swapped);
    pm_tag(&stream, PM_N_NUMBERS, array_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    put_i32_value(&value, 0, swapped);
    put_i32_value(&value, 2, swapped);
    put_i32_value(&value, 4, swapped);
    put_i32_value(&value, 5, swapped);
    pm_tag(&stream, PM_N_SET_VALUES, set_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    put_i32_value(&value, 1, swapped);
    put_i32_value(&value, 99, swapped);
    put_i32_value(&value, 1, swapped);
    put_i32_value(&value, 7, swapped);
    put_i32_value(&value, 8, swapped);
    pm_tag(&stream, PM_N_MAP_VALUE, map_nodes, 3U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    put_i32_value(&value, optional_present ? 1 : 0, swapped);
    if (optional_present) {
        put_i32_value(&value, 33, swapped);
    }
    pm_tag(&stream, PM_N_OPT, optional_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_u8(&value, 5U);
    pm_tag(&stream, PM_N_PLAIN_BYTE, byte_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_fname_value(&value, PM_N_MUNICH, swapped);
    pm_tag(&stream, PM_N_ENUM_NAME, enum_byte_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos,
           swapped);
    pm_terminator(&stream, swapped);
    (void)body_wire;
    return stream;
}

static int apply_mutation(uasset_package* package, const uasset_property_mutation* mutation,
                          const uasset_property_mutation_context* context, uasset_error* error) {
    uasset_error local;
    uasset_error* target = error != NULL ? error : &local;
    const uasset_status status =
        uasset_package_apply_property_mutation(package, 0U, mutation, context, target);
    if (status != UASSET_OK) {
        fprintf(stderr, "mutation error: %s\n", target->message);
    }
    return status == UASSET_OK;
}

static void test_nested_and_top_level(void) {
    const pm_wire stream = build_base_stream(0, 0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uint8_t baseline[32768];
    size_t baseline_size = 0U;
    CHECK(pm_copy_payload(package, 0U, baseline, sizeof(baseline), &baseline_size));
    uasset_export_info before_info;
    memset(&before_info, 0, sizeof(before_info));
    CHECK(uasset_package_get_export(package, 0U, &before_info, NULL) == UASSET_OK);

    /* Replace nested struct leaf. */
    {
        const uasset_property_path_segment path[] = {pm_field_segment("Outer"),
                                                     pm_field_segment("Count")};
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        value.signed_integer = 42;
        uasset_property_mutation mutation =
            pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Outer", &decoded, NULL));
        if (decoded != NULL) {
            uint32_t count = 0U;
            CHECK(pm_find_child_named(decoded, 0U, "Count", &count));
            CHECK(pm_node_int32(decoded, count, 42));
            uint32_t label = 0U;
            CHECK(pm_find_child_named(decoded, 0U, "Label", &label));
            CHECK(pm_node_string(decoded, label, "abc"));
            uasset_property_value_release(decoded);
        }
    }
    uint8_t after_same[32768];
    size_t after_same_size = 0U;
    CHECK(pm_copy_payload(package, 0U, after_same, sizeof(after_same), &after_same_size));
    CHECK(after_same_size == baseline_size);
    uasset_export_info same_info;
    memset(&same_info, 0, sizeof(same_info));
    CHECK(uasset_package_get_export(package, 0U, &same_info, NULL) == UASSET_OK);
    CHECK(same_info.script_serialization_end_offset == before_info.script_serialization_end_offset);

    /* Replace nested variable-length FString and propagate sizes. */
    {
        const char* replacement = "a much longer label";
        const uasset_property_path_segment path[] = {pm_field_segment("Outer"),
                                                     pm_field_segment("Label")};
        uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_STRING);
        value.text = replacement;
        uasset_property_mutation mutation =
            pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        const int64_t delta = (int64_t)strlen(replacement) - (int64_t)strlen("abc");
        uint8_t grown[32768];
        size_t grown_size = 0U;
        CHECK(pm_copy_payload(package, 0U, grown, sizeof(grown), &grown_size));
        CHECK(grown_size == baseline_size + (size_t)delta);
        uasset_export_info grown_info;
        memset(&grown_info, 0, sizeof(grown_info));
        CHECK(uasset_package_get_export(package, 0U, &grown_info, NULL) == UASSET_OK);
        CHECK(grown_info.script_serialization_end_offset ==
              before_info.script_serialization_end_offset + delta);
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Outer", &decoded, NULL));
        if (decoded != NULL) {
            uint32_t label = 0U;
            CHECK(pm_find_child_named(decoded, 0U, "Label", &label));
            CHECK(pm_node_string(decoded, label, replacement));
            uasset_property_value_release(decoded);
        }
    }

    /* Remove nested struct field. */
    {
        const uasset_property_path_segment path[] = {pm_field_segment("Outer"),
                                                     pm_field_segment("Flag")};
        uasset_property_mutation mutation =
            pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REMOVE, NULL);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Outer", &decoded, NULL));
        if (decoded != NULL) {
            uint32_t node = 0U;
            CHECK(!pm_find_child_named(decoded, 0U, "Flag", &node));
            CHECK(pm_find_child_named(decoded, 0U, "Count", &node));
            uasset_property_value_release(decoded);
        }
    }

    /* Insert nested struct field with an explicit descriptor. */
    {
        uasset_property_type_node nodes[1];
        memset(nodes, 0, sizeof(nodes));
        nodes[0].name.index = PM_N_INT_PROPERTY;
        uasset_property_tag_desc tag;
        memset(&tag, 0, sizeof(tag));
        tag.struct_size = (uint32_t)sizeof(tag);
        tag.name.index = PM_N_EXTRA;
        tag.type_nodes = nodes;
        tag.type_node_count = 1U;
        const uasset_property_path_segment path[] = {pm_field_segment("Outer"),
                                                     pm_field_segment("Extra")};
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        value.signed_integer = 7;
        uasset_property_mutation mutation =
            pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_INSERT, &value);
        mutation.insert_tag = &tag;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Outer", &decoded, NULL));
        if (decoded != NULL) {
            uint32_t node = 0U;
            CHECK(pm_find_child_named(decoded, 0U, "Extra", &node));
            CHECK(pm_node_int32(decoded, node, 7));
            uasset_property_value_release(decoded);
        }
    }

    /* Insert a new top-level property. */
    {
        uasset_property_type_node nodes[1];
        memset(nodes, 0, sizeof(nodes));
        nodes[0].name.index = PM_N_STR_PROPERTY;
        uasset_property_tag_desc tag;
        memset(&tag, 0, sizeof(tag));
        tag.struct_size = (uint32_t)sizeof(tag);
        tag.name.index = PM_N_EXTRA;
        tag.type_nodes = nodes;
        tag.type_node_count = 1U;
        const uasset_property_path_segment path[] = {pm_field_segment("Extra")};
        uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_STRING);
        value.text = "hello";
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_INSERT, &value);
        mutation.insert_tag = &tag;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Extra", &decoded, NULL));
        if (decoded != NULL) {
            CHECK(pm_node_string(decoded, 0U, "hello"));
            uasset_property_value_release(decoded);
        }
    }

    /* Save and reopen after variable-length edits. */
    {
        uint8_t* bytes = NULL;
        size_t size = 0U;
        CHECK(uasset_package_write_memory(package, NULL, &bytes, &size, &error) == UASSET_OK &&
              bytes != NULL && size > 0U);
        uasset_open_options options;
        memset(&options, 0, sizeof(options));
        uasset_open_options_init(&options);
        options.verify_saved_hash = 1U;
        uasset_package* reopened = uasset_package_open_memory(bytes, size, &options, &error);
        CHECK(reopened != NULL);
        if (reopened != NULL) {
            uasset_property_value* decoded = NULL;
            CHECK(pm_decode_property_named(reopened, 0U, "Outer", &decoded, NULL));
            if (decoded != NULL) {
                uint32_t label = 0U;
                CHECK(pm_find_child_named(decoded, 0U, "Label", &label));
                CHECK(pm_node_string(decoded, label, "a much longer label"));
                uasset_property_value_release(decoded);
            }
            uasset_package_release(reopened);
        }
        uasset_buffer_release(bytes);
    }
    uasset_package_release(package);
}

static void test_transaction_rollback_and_commit(void) {
    const pm_wire stream = build_base_stream(0, 0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    const uasset_property_path_segment path[] = {pm_field_segment("Outer"),
                                                 pm_field_segment("Count")};
    uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
    value.signed_integer = 99;
    uasset_property_mutation mutation =
        pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &value);

    uasset_package_transaction* transaction = NULL;
    CHECK(uasset_package_transaction_begin(package, &transaction, &error) == UASSET_OK &&
          transaction != NULL);
    if (transaction == NULL) {
        uasset_package_release(package);
        return;
    }
    uasset_package* staged = uasset_package_transaction_package(transaction);
    CHECK(staged != NULL);
    if (staged != NULL) {
        CHECK(uasset_package_apply_property_mutation(staged, 0U, &mutation, NULL, &error) ==
              UASSET_OK);
        uasset_property_value* staged_value = NULL;
        CHECK(pm_decode_property_named(staged, 0U, "Outer", &staged_value, NULL));
        if (staged_value != NULL) {
            uint32_t node = 0U;
            CHECK(pm_find_child_named(staged_value, 0U, "Count", &node));
            CHECK(pm_node_int32(staged_value, node, 99));
            uasset_property_value_release(staged_value);
        }
    }
    uasset_property_value* live_value = NULL;
    CHECK(pm_decode_property_named(package, 0U, "Outer", &live_value, NULL));
    if (live_value != NULL) {
        uint32_t node = 0U;
        CHECK(pm_find_child_named(live_value, 0U, "Count", &node));
        CHECK(pm_node_int32(live_value, node, 5));
        uasset_property_value_release(live_value);
    }
    uasset_package_transaction_rollback(transaction);
    uasset_property_value* after_rollback = NULL;
    CHECK(pm_decode_property_named(package, 0U, "Outer", &after_rollback, NULL));
    if (after_rollback != NULL) {
        uint32_t node = 0U;
        CHECK(pm_find_child_named(after_rollback, 0U, "Count", &node));
        CHECK(pm_node_int32(after_rollback, node, 5));
        uasset_property_value_release(after_rollback);
    }
    uasset_package_transaction_release(transaction);

    /* Failed staged op leaves staged and live unchanged; commit publishes. */
    CHECK(uasset_package_transaction_begin(package, &transaction, &error) == UASSET_OK);
    staged = uasset_package_transaction_package(transaction);
    if (staged != NULL) {
        const uasset_property_path_segment bad_path[] = {pm_field_segment("Outer"),
                                                         pm_field_segment("Missing")};
        uasset_property_mutation bad =
            pm_mutation(bad_path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(uasset_package_apply_property_mutation(staged, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_apply_property_mutation(staged, 0U, &mutation, NULL, &error) ==
              UASSET_OK);
    }
    uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(uasset_package_transaction_commit(transaction, NULL, &bytes, &size, &error) ==
              UASSET_OK &&
          bytes != NULL && size > 0U);
    uasset_buffer_release(bytes);
    uasset_package_transaction_release(transaction);
    uasset_property_value* committed = NULL;
    CHECK(pm_decode_property_named(package, 0U, "Outer", &committed, NULL));
    if (committed != NULL) {
        uint32_t node = 0U;
        CHECK(pm_find_child_named(committed, 0U, "Count", &node));
        CHECK(pm_node_int32(committed, node, 99));
        uasset_property_value_release(committed);
    }
    uasset_package_release(package);
}

static void test_errors_struct_size_and_unchanged(void) {
    const pm_wire stream = build_base_stream(0, 0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uint8_t before[32768];
    size_t before_size = 0U;
    CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));

    const uasset_property_path_segment good_path[] = {pm_field_segment("Outer"),
                                                      pm_field_segment("Count")};
    uasset_property_mutation_value good_value =
        pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
    good_value.signed_integer = 6;
    uasset_property_mutation good =
        pm_mutation(good_path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &good_value);

    CHECK(uasset_package_apply_property_mutation(NULL, 0U, &good, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_apply_property_mutation(package, 0U, NULL, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    {
        uasset_property_mutation too_small = good;
        too_small.struct_size = 1U;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &too_small, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    }
    {
        uasset_property_mutation bad = good;
        bad.reserved = 1U;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    {
        uasset_property_mutation bad = good;
        bad.operation = 77U;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    {
        uasset_property_mutation bad = good;
        bad.path = NULL;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        bad = good;
        bad.path_count = 0U;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    {
        uasset_property_path_segment bad_path[1] = {pm_field_segment("")};
        uasset_property_mutation bad =
            pm_mutation(bad_path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &good_value);
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        bad_path[0] = pm_field_segment("Count");
        bad.path = bad_path;
        bad_path[0].kind = 99U;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    {
        uasset_property_mutation bad = good;
        bad.value = NULL;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    {
        uasset_property_mutation_value bad_value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_BOOLEAN);
        bad_value.boolean = 2U;
        uasset_property_mutation bad =
            pm_mutation(good_path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &bad_value);
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_property_mutation_value invalid_kind =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_RAW_BYTES);
        invalid_kind.bytes_size = 3U;
        invalid_kind.bytes = NULL;
        bad.value = &invalid_kind;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        invalid_kind.kind = 999U;
        invalid_kind.bytes_size = 0U;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    {
        uasset_property_mutation_context bad_context;
        memset(&bad_context, 0, sizeof(bad_context));
        bad_context.reserved0 = 1U;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &good, &bad_context, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        memset(&bad_context, 0, sizeof(bad_context));
        bad_context.immutable_field_count = 1U;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &good, &bad_context, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    {
        const uasset_property_path_segment missing[] = {pm_field_segment("Missing")};
        uasset_property_mutation bad =
            pm_mutation(missing, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &good_value);
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        const uasset_property_path_segment count_path[] = {pm_field_segment("Outer"),
                                                           pm_field_segment("Count")};
        uasset_property_mutation_value out_of_range =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        out_of_range.signed_integer = 1LL << 40;
        bad = pm_mutation(count_path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &out_of_range);
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        bad = pm_mutation(count_path, 2U, UASSET_PROPERTY_MUTATION_INSERT, &good_value);
        CHECK(uasset_package_apply_property_mutation(package, 0U, &bad, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_apply_property_mutation(package, 99U, &good, NULL, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    uint8_t after[32768];
    size_t after_size = 0U;
    CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
    CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);

    /* Zero-initializable struct_size=0 is accepted when the required fields are set. */
    {
        const pm_wire zero_stream = build_base_stream(0, 0);
        uasset_package* zero_package = pm_make_package(&zero_stream, &error);
        CHECK(zero_package != NULL);
        if (zero_package != NULL) {
            uasset_property_path_segment path_segments[2] = {good_path[0], good_path[1]};
            path_segments[0].struct_size = 0U;
            path_segments[1].struct_size = 0U;
            uasset_property_mutation_value zero_value = good_value;
            zero_value.struct_size = 0U;
            uasset_property_mutation zero_mutation;
            memset(&zero_mutation, 0, sizeof(zero_mutation));
            zero_mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
            zero_mutation.path = path_segments;
            zero_mutation.path_count = 2U;
            zero_mutation.value = &zero_value;
            uasset_property_mutation_context zero_context;
            memset(&zero_context, 0, sizeof(zero_context));
            uasset_error zero_error;
            memset(&zero_error, 0, sizeof(zero_error));
            const uasset_status zero_status = uasset_package_apply_property_mutation(
                zero_package, 0U, &zero_mutation, &zero_context, &zero_error);
            if (zero_status != UASSET_OK) {
                fprintf(stderr, "zero status error: %s\n", zero_error.message);
            }
            CHECK(zero_status == UASSET_OK);
            uasset_package_release(zero_package);
        }
    }
    uasset_package_release(package);
}

static void test_selectors_and_ambiguous_targets(void) {
    /* Duplicate names are ambiguous unless selected by exact GUID. */
    {
        pm_wire stream;
        memset(&stream, 0, sizeof(stream));
        const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
        const uint32_t guid_a[4] = {1U, 2U, 3U, 4U};
        const uint32_t guid_b[4] = {5U, 6U, 7U, 8U};
        pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0x02U, 0, guid_a, (const uint8_t*)"\x01\0\0\0",
               4U, 0);
        pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0x02U, 0, guid_b, (const uint8_t*)"\x02\0\0\0",
               4U, 0);
        pm_terminator(&stream, 0);
        uasset_error error;
        memset(&error, 0, sizeof(error));
        uasset_package* package = pm_make_package(&stream, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            uasset_property_mutation_value value =
                pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
            value.signed_integer = 9;
            uasset_property_path_segment path[1] = {pm_field_segment("Count")};
            uasset_property_mutation mutation =
                pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
            CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            path[0].has_property_guid = 1U;
            pm_guid_bytes(guid_b, path[0].property_guid);
            CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
                  UASSET_OK);
            uasset_property_value* first = NULL;
            uasset_property_value* second = NULL;
            CHECK(uasset_package_decode_export_property_value(package, 0U, 0U, &first, NULL) ==
                  UASSET_OK);
            CHECK(uasset_package_decode_export_property_value(package, 0U, 1U, &second, NULL) ==
                  UASSET_OK);
            if (first != NULL && second != NULL) {
                CHECK(pm_node_int32(first, 0U, 1));
                CHECK(pm_node_int32(second, 0U, 9));
            }
            uasset_property_value_release(first);
            uasset_property_value_release(second);
            uasset_package_release(package);
        }
    }
    /* Array index selects among repeated property names. */
    {
        pm_wire stream;
        memset(&stream, 0, sizeof(stream));
        const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
        const uint8_t one[4] = {1U, 0U, 0U, 0U};
        const uint8_t two[4] = {2U, 0U, 0U, 0U};
        pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0x01U, 0, NULL, one, 4U, 0);
        pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0x01U, 1, NULL, two, 4U, 0);
        pm_terminator(&stream, 0);
        uasset_error error;
        memset(&error, 0, sizeof(error));
        uasset_package* package = pm_make_package(&stream, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            uasset_property_mutation_value value =
                pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
            value.signed_integer = 12;
            uasset_property_path_segment path[1] = {pm_field_segment("Count")};
            path[0].array_index = 1;
            uasset_property_mutation mutation =
                pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
            CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
                  UASSET_OK);
            uasset_property_value* first = NULL;
            uasset_property_value* second = NULL;
            CHECK(uasset_package_decode_export_property_value(package, 0U, 0U, &first, NULL) ==
                  UASSET_OK);
            CHECK(uasset_package_decode_export_property_value(package, 0U, 1U, &second, NULL) ==
                  UASSET_OK);
            if (first != NULL && second != NULL) {
                CHECK(pm_node_int32(first, 0U, 1));
                CHECK(pm_node_int32(second, 0U, 12));
            }
            uasset_property_value_release(first);
            uasset_property_value_release(second);
            uasset_package_release(package);
        }
    }
}

int main(void) {
    test_nested_and_top_level();
    test_transaction_rollback_and_commit();
    test_errors_struct_size_and_unchanged();
    test_selectors_and_ambiguous_targets();
    if (GFailures != 0) {
        fprintf(stderr, "%d property mutation core check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.property.property_mutation\n");
    return 0;
}
