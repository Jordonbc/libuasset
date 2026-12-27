// SPDX-License-Identifier: MPL-2.0

#include "support/api/c_abi_acceptance_fixture.h"
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>

#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/container_semantics.h>
#include <libuasset/advanced/property/core_struct.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/name_property.h>
#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/object_reference_property.h>
#include <libuasset/advanced/property/property_convert_write.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/reference_values.h>
#include <libuasset/advanced/property/tagged_native.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>
#include <libuasset/advanced/property/values.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static unsigned GFailures;

static void put_u32(uint8_t* out, uint32_t value, uint8_t swapped) {
    for (uint32_t i = 0U; i < 4U; ++i) {
        const uint32_t shift = swapped ? (3U - i) * 8U : i * 8U;
        out[i] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

enum {
    N_INT_PROPERTY = 6,
    N_STR_PROPERTY,
    N_BOOL_PROPERTY,
    N_OBJECT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_GUID,
    N_CAPTION,
    N_COUNTER,
    N_ENABLED,
    N_REFERENCE,
    N_NUMBERS,
    N_ID,
    N_EXTRA
};

static uint8_t* serialize(uasset_package* package, size_t* size) {
    uint8_t* data = NULL;
    uasset_error error = {0};
    CHECK(uasset_package_write_memory(package, NULL, &data, size, &error) == UASSET_OK);
    if (error.code != UASSET_OK)
        fprintf(stderr, "serialize: %s\n", error.message);
    return data;
}

static uasset_package* reopen(const uint8_t* data, size_t size) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_error error = {0};
    uasset_package* package = uasset_package_open_memory(data, size, &options, &error);
    CHECK(package != NULL);
    if (error.code != UASSET_OK)
        fprintf(stderr, "open: %s\n", error.message);
    return package;
}

static uasset_tagged_property_list*
discover(uasset_package* package, uasset_object_property_frame* frame, uint32_t export_index) {
    uasset_tagged_property_list* list = NULL;
    memset(frame, 0, sizeof(*frame));
    uasset_error error = {0};
    CHECK(uasset_package_read_export_properties(package, export_index, frame, &list, &error) ==
              UASSET_OK &&
          list != NULL);
    CHECK(frame->stream.offset == 0U);
    if (error.code != UASSET_OK)
        fprintf(stderr, "discover: %s\n", error.message);
    return list;
}

static uint32_t find_ordinal(uasset_tagged_property_list* list, uint32_t name_index) {
    for (uint32_t i = 0U; i < uasset_tagged_property_list_count(list); ++i) {
        uasset_tagged_property_info info = {0};
        if (uasset_tagged_property_list_get(list, i, &info, NULL) == UASSET_OK &&
            info.name.index == (int32_t)name_index) {
            return i;
        }
    }
    return UINT32_MAX;
}

static void check_invariants(uasset_package* package, const uint8_t opaque[4],
                             uint32_t expected_tags, uasset_status expected_hash_status) {
    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* list = discover(package, &frame, 2U);
    CHECK(list != NULL && uasset_tagged_property_list_count(list) == expected_tags);
    uasset_tagged_property_list_release(list);
    uasset_error validation_error = {0};
    CHECK(uasset_package_validate(package, 0U, &validation_error) == UASSET_OK);
    CHECK(uasset_package_validate(package, 1U, &validation_error) == expected_hash_status);
    CHECK(validation_error.code == expected_hash_status);
    uasset_export_info info = {0};
    CHECK(uasset_package_get_export(package, 2U, &info, NULL) == UASSET_OK &&
          info.has_script_offsets != 0U && info.script_serialization_start_offset == 0 &&
          info.script_serialization_end_offset > 0 &&
          info.script_serialization_end_offset < info.serial_size);
    const uint8_t* raw = NULL;
    size_t size = 0U;
    CHECK(uasset_package_get_export_payload(package, 2U, &raw, &size, NULL) == UASSET_OK &&
          raw != NULL && size == (size_t)info.script_serialization_end_offset + 4U);
    CHECK(raw[(size_t)info.script_serialization_end_offset] == 0U);
    const uint8_t* unrelated = NULL;
    size_t unrelated_size = 0U;
    CHECK(uasset_package_get_export_payload(package, 1U, &unrelated, &unrelated_size, NULL) ==
              UASSET_OK &&
          unrelated != NULL && unrelated_size >= 30U && memcmp(unrelated + 26U, opaque, 4U) == 0);
    uasset_object_property_frame bool_frame = {0};
    uasset_tagged_property_list* bool_list = discover(package, &bool_frame, 0U);
    CHECK(bool_list != NULL && uasset_tagged_property_list_count(bool_list) == 2U);
    uasset_tagged_property_list_release(bool_list);
}

static void run_proof_workflow(int swapped) {
    uint8_t* initial = NULL;
    size_t initial_size = 0U;
    size_t script_end = 0U;
    uasset_test_build_c_abi_acceptance_proof_package(swapped, &initial, &initial_size, &script_end);
    CHECK(initial != NULL && initial_size > 0U && script_end > 0U);
    if (!initial)
        return;
    uasset_package* package = reopen(initial, initial_size);
    CHECK(package != NULL);
    if (!package) {
        uasset_buffer_release(initial);
        return;
    }
    uasset_error error = {0};
    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* list = discover(package, &frame, 0U);
    CHECK(list != NULL && uasset_tagged_property_list_count(list) == 4U);
    const uint32_t caption = find_ordinal(list, N_CAPTION);
    const uint32_t counter = find_ordinal(list, N_COUNTER);
    const uint32_t numbers = find_ordinal(list, N_NUMBERS);
    uasset_tagged_property_list_release(list);
    CHECK(caption == 0U && counter != UINT32_MAX && numbers != UINT32_MAX);

    const uasset_typed_container_schema_step schema[2] = {
        {UASSET_TYPED_CONTAINER_ARRAY, 0U, 0U, "ArrayProperty", NULL, NULL},
        {UASSET_TYPED_CONTAINER_NUMERIC, UASSET_NUMERIC_INT32, 0U, "IntProperty", NULL, NULL}};
    uint8_t numbers_wire[12] = {0};
    put_u32(numbers_wire, 2U, (uint8_t)(swapped ? 1U : 0U));
    put_u32(numbers_wire + 4U, 11U, (uint8_t)(swapped ? 1U : 0U));
    put_u32(numbers_wire + 8U, 22U, (uint8_t)(swapped ? 1U : 0U));
    uasset_typed_container_node insert_node = {0};
    insert_node.kind = UASSET_TYPED_CONTAINER_NUMERIC;
    insert_node.value.numeric.kind = UASSET_NUMERIC_INT32;
    insert_node.value.numeric.value.i32 = 33;
    uint8_t* modified_numbers = NULL;
    size_t modified_numbers_size = 0U;
    CHECK(uasset_transform_typed_container_value(
              package, schema, 2U, numbers_wire, sizeof(numbers_wire), (uint8_t)(swapped ? 1U : 0U),
              UASSET_TYPED_CONTAINER_EDIT_REPLACE, 0U, 1U, 0U, &insert_node, 1U, &modified_numbers,
              &modified_numbers_size, &error) == UASSET_OK &&
          modified_numbers != NULL && modified_numbers_size == 12U);
    uasset_property_type_node int_nodes[2] = {{{N_ARRAY_PROPERTY, 0}, 1}, {{N_INT_PROPERTY, 0}, 0}};
    uasset_property_tag_desc numbers_tag = {0};
    numbers_tag.struct_size = sizeof(numbers_tag);
    numbers_tag.name.index = N_NUMBERS;
    numbers_tag.type_nodes = int_nodes;
    numbers_tag.type_node_count = 2U;
    CHECK(uasset_package_replace_tagged_property(package, 0U, numbers, &numbers_tag,
                                                 modified_numbers, modified_numbers_size,
                                                 &error) == UASSET_OK);
    uasset_buffer_release(modified_numbers);

    const uasset_property_type_node str_nodes[1] = {{{N_STR_PROPERTY, 0}, 0}};
    uasset_property_tag_desc extra_tag = {0};
    extra_tag.struct_size = sizeof(extra_tag);
    extra_tag.name.index = N_EXTRA;
    extra_tag.type_nodes = str_nodes;
    extra_tag.type_node_count = 1U;
    uint8_t hello[7] = {0};
    put_u32(hello, 3U, (uint8_t)(swapped ? 1U : 0U));
    hello[4] = 'H';
    hello[5] = 'e';
    hello[6] = 0U;
    CHECK(uasset_package_insert_tagged_property(package, 0U, 4U, &extra_tag, hello, sizeof(hello),
                                                &error) == UASSET_OK);
    list = discover(package, &frame, 0U);
    CHECK(list != NULL && uasset_tagged_property_list_count(list) == 5U);
    uasset_tagged_property_list_release(list);
    CHECK(uasset_package_remove_tagged_property(package, 0U, 4U, &error) == UASSET_OK);

    uint8_t long_text[15] = {0};
    put_u32(long_text, 11U, (uint8_t)(swapped ? 1U : 0U));
    memcpy(long_text + 4U, "ContentXYZ", 10U);
    long_text[14] = 0U;
    uasset_property_tag_desc caption_tag = {0};
    caption_tag.struct_size = sizeof(caption_tag);
    caption_tag.name.index = N_CAPTION;
    caption_tag.type_nodes = str_nodes;
    caption_tag.type_node_count = 1U;
    CHECK(uasset_package_replace_tagged_property(package, 0U, caption, &caption_tag, long_text,
                                                 sizeof(long_text), &error) == UASSET_OK);

    frame = (uasset_object_property_frame){0};
    list = discover(package, &frame, 0U);
    uasset_tagged_property_list_release(list);
    const uasset_tagged_stream_range range = {0U, frame.stream.length, 0U, 1U};
    CHECK(uasset_package_edit_container_value(package, &range, numbers, NULL,
                                              UASSET_TYPED_CONTAINER_EDIT_INSERT, 0U, 2U, 0U,
                                              &insert_node, 1U, &error) == UASSET_OK);
    frame = (uasset_object_property_frame){0};
    list = discover(package, &frame, 0U);
    uasset_tagged_property_list_release(list);
    uasset_value_type_desc destination = {0};
    destination.struct_size = sizeof(destination);
    destination.type_name = "Int64Property";
    uasset_property_value* converted = NULL;
    CHECK(uasset_package_convert_property_value(package, &frame.stream, counter, &destination, NULL,
                                                &converted, &error) == UASSET_OK);
    CHECK(converted != NULL);
    uasset_property_value_release(converted);

    size_t first_size = 0U;
    uint8_t* first = serialize(package, &first_size);
    CHECK(first != NULL && first_size > 0U);
    uasset_package_release(package);
    package = reopen(first, first_size);
    CHECK(package != NULL);
    if (package) {
        frame = (uasset_object_property_frame){0};
        list = discover(package, &frame, 0U);
        CHECK(list != NULL && find_ordinal(list, N_CAPTION) == 0U);
        uasset_tagged_property_list_release(list);
        const uasset_tagged_stream_range reopened_range = {0U, frame.stream.length, 0U, 1U};
        uasset_fstring_value* text = NULL;
        CHECK(uasset_package_get_fstring_property(package, &reopened_range, caption, &text,
                                                  &error) == UASSET_OK &&
              text != NULL);
        uasset_fstring_view view = {0};
        CHECK(uasset_fstring_get_view(text, &view, &error) == UASSET_OK &&
              view.form == UASSET_FSTRING_ANSI && view.units == 10U && view.ansi != NULL &&
              memcmp(view.ansi, "Content", 7U) == 0);
        uasset_fstring_release(text);
        uasset_numeric_value got = {0};
        CHECK(uasset_package_get_numeric_property(package, &reopened_range, counter, &got,
                                                  &error) == UASSET_OK &&
              got.kind == UASSET_NUMERIC_INT64 && got.value.i64 == 7);
        size_t second_size = 0U;
        uint8_t* second = serialize(package, &second_size);
        CHECK(second != NULL && second_size == first_size &&
              memcmp(second, first, first_size) == 0);
        uasset_buffer_release(second);
        uasset_package_release(package);
    }
    uasset_buffer_release(first);
    uasset_buffer_release(initial);
}

static void run_workflow(int swapped) {
    uint8_t* initial = NULL;
    size_t initial_size = 0U;
    size_t script_end = 0U;
    uint8_t opaque[4] = {0};
    uasset_test_build_c_abi_acceptance_package(swapped, &initial, &initial_size, &script_end,
                                               opaque);
    CHECK(initial != NULL && initial_size > 0U && script_end > 0U);
    if (!initial) {
        return;
    }
    const uint8_t sw = swapped ? 1U : 0U;

    /* Step 1 & 2: open existing supported uncooked package, discover streams. */
    uasset_package* package = reopen(initial, initial_size);
    CHECK(package != NULL);
    if (!package) {
        uasset_buffer_release(initial);
        return;
    }
    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* list = discover(package, &frame, 2U);
    CHECK(list != NULL && uasset_tagged_property_list_count(list) == 4U);
    const uint32_t caption = find_ordinal(list, N_CAPTION);
    const uint32_t counter = find_ordinal(list, N_COUNTER);
    const uint32_t reference = find_ordinal(list, N_REFERENCE);
    const uint32_t numbers = find_ordinal(list, N_NUMBERS);
    uasset_tagged_property_list_release(list);
    CHECK(caption == 0U && counter != UINT32_MAX && reference != UINT32_MAX &&
          numbers != UINT32_MAX);
    uasset_object_property_frame bool_frame = {0};
    uasset_tagged_property_list* bool_list = discover(package, &bool_frame, 0U);
    CHECK(bool_list != NULL && uasset_tagged_property_list_count(bool_list) == 2U);
    const uint32_t enabled = find_ordinal(bool_list, N_ENABLED);
    const uint32_t id = find_ordinal(bool_list, N_ID);
    uasset_tagged_property_list_release(bool_list);
    CHECK(enabled == 0U && id == 1U);

    /* Step 3: scalar, string, reference, struct (native Guid) and container edits. */
    uasset_error error = {0};
    const uasset_numeric_value replacement = {UASSET_NUMERIC_INT32, {.i32 = 91}};
    CHECK(uasset_package_set_numeric_property(package, &frame.stream, counter, &replacement,
                                              &error) == UASSET_OK);
    CHECK(uasset_package_set_bool_property(package, &bool_frame.stream, enabled, 0U, &error) ==
          UASSET_OK);
    CHECK(uasset_package_set_object_ref_property(package, &frame.stream, reference,
                                                 UASSET_REFERENCE_PROPERTY_OBJECT, -1,
                                                 &error) == UASSET_OK);
    uasset_core_struct_value guid = {0};
    guid.kind = UASSET_CORE_GUID;
    guid.value.guid_words[0] = 0x11223344U;
    guid.value.guid_words[1] = 0x55667788U;
    guid.value.guid_words[2] = 0x99AABBCBU;
    guid.value.guid_words[3] = 0xDDEEFF00U;
    CHECK(uasset_package_set_native_core_struct_property(package, &bool_frame.stream, id, &guid,
                                                         &error) == UASSET_OK);
    const uasset_typed_container_schema_step schema[2] = {
        {UASSET_TYPED_CONTAINER_ARRAY, 0U, 0U, "ArrayProperty", NULL, NULL},
        {UASSET_TYPED_CONTAINER_NUMERIC, UASSET_NUMERIC_INT32, 0U, "IntProperty", NULL, NULL}};
    uint8_t numbers_wire[12] = {0};
    put_u32(numbers_wire, 2U, (uint8_t)(swapped ? 1U : 0U));
    put_u32(numbers_wire + 4U, 11U, sw);
    put_u32(numbers_wire + 8U, 22U, sw);
    uasset_typed_container_node insert_node = {0};
    insert_node.kind = UASSET_TYPED_CONTAINER_NUMERIC;
    insert_node.value.numeric.kind = UASSET_NUMERIC_INT32;
    insert_node.value.numeric.value.i32 = 33;
    const uasset_tagged_stream_range range = {0U, frame.stream.length, 2U, 1U};
    uint8_t* modified_numbers = NULL;
    size_t modified_numbers_size = 0U;
    CHECK(uasset_transform_typed_container_value(
              package, schema, 2U, numbers_wire, sizeof(numbers_wire), sw,
              UASSET_TYPED_CONTAINER_EDIT_REPLACE, 0U, 1U, 0U, &insert_node, 1U, &modified_numbers,
              &modified_numbers_size, &error) == UASSET_OK &&
          modified_numbers != NULL && modified_numbers_size == 12U);
    uasset_buffer_release(modified_numbers);
    /* Step 5 & 6: serialize/reopen, validate invariants, deterministic second write. */
    check_invariants(package, opaque, 4U, UASSET_ERROR_UNSUPPORTED_OPERATION);
    size_t first_size = 0U;
    uint8_t* first = serialize(package, &first_size);
    CHECK(first != NULL && first_size > 0U);
    uasset_package_release(package);
    package = reopen(first, first_size);
    CHECK(package != NULL);
    if (!package) {
        uasset_buffer_release(first);
        uasset_buffer_release(initial);
        return;
    }
    check_invariants(package, opaque, 4U, UASSET_OK);

    frame = (uasset_object_property_frame){0};
    list = discover(package, &frame, 2U);
    CHECK(list != NULL && find_ordinal(list, N_CAPTION) == 0U);
    uasset_tagged_property_list_release(list);
    uasset_fstring_value* text = NULL;
    CHECK(uasset_package_get_fstring_property(package, &range, caption, &text, &error) ==
              UASSET_OK &&
          text != NULL);
    uasset_fstring_view text_view = {0};
    CHECK(uasset_fstring_get_view(text, &text_view, &error) == UASSET_OK &&
          text_view.form == UASSET_FSTRING_ANSI && text_view.units == 2U &&
          text_view.ansi != NULL && memcmp(text_view.ansi, "Hi", 2U) == 0);
    uasset_fstring_release(text);
    uasset_numeric_value got = {0};
    CHECK(uasset_package_get_numeric_property(package, &range, counter, &got, &error) ==
              UASSET_OK &&
          got.kind == UASSET_NUMERIC_INT32 && got.value.i32 == 91);
    uasset_object_property_frame bool_frame_after = {0};
    uasset_tagged_property_list* bool_list_after = discover(package, &bool_frame_after, 0U);
    CHECK(bool_list_after != NULL && uasset_tagged_property_list_count(bool_list_after) == 2U);
    uasset_tagged_property_list_release(bool_list_after);
    const uasset_tagged_stream_range bool_range = {0U, bool_frame_after.stream.length, 0U, 1U};
    uint8_t flag = 99U;
    CHECK(uasset_package_get_bool_property(package, &bool_range, enabled, &flag, &error) ==
              UASSET_OK &&
          flag == 0U);
    uasset_core_struct_value got_guid = {0};
    CHECK(uasset_package_get_native_core_struct_property(package, &bool_range, id, &got_guid,
                                                         &error) == UASSET_OK &&
          got_guid.kind == UASSET_CORE_GUID && got_guid.value.guid_words[0] == 0x11223344U);
    CHECK(uasset_property_value_get_node(NULL, 0U, NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);

    size_t second_size = 0U;
    uint8_t* second = serialize(package, &second_size);
    CHECK(second != NULL && second_size == first_size && memcmp(second, first, first_size) == 0);

    /* Step 7: atomic failure — an out-of-range property edit leaves bytes intact. */
    const uasset_numeric_value bad = {UASSET_NUMERIC_INT32, {.i32 = 123}};
    CHECK(uasset_package_set_numeric_property(package, &range, 999U, &bad, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.no_output == 1U && error.message[0] != '\0');
    size_t after_size = 0U;
    uint8_t* after = serialize(package, &after_size);
    CHECK(after_size == first_size && memcmp(after, first, first_size) == 0);

    uasset_buffer_release(after);
    uasset_buffer_release(second);
    uasset_buffer_release(first);
    uasset_buffer_release(initial);
    uasset_package_release(package);
}

int main(void) {
    run_workflow(0);
    run_workflow(1);
    run_proof_workflow(0);
    run_proof_workflow(1);
    if (GFailures == 0) {
        printf("[PASS] integration.c.c_abi_acceptance_workflow\n");
        return 0;
    }
    fprintf(stderr, "%u C ABI acceptance workflow check(s) failed\n", GFailures);
    return 1;
}
