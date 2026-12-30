// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/transaction.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_mutation.h>
#include <libuasset/advanced/property/struct_decode.h>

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

static uasset_status apply_status(uasset_package* package, const uasset_property_mutation* mutation,
                                  const uasset_property_mutation_context* context) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    const uasset_status status =
        uasset_package_apply_property_mutation(package, 0U, mutation, context, &error);
    if (status != UASSET_OK) {
        fprintf(stderr, "status %d: %s\n", (int)status, error.message);
    }
    return status;
}

static pm_wire build_base_stream(int swapped, int optional_present) {
    pm_wire stream;
    pm_wire body;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    memcpy(&body, &value, sizeof(body));
    const pm_type struct_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_STRUCT_PROPERTY, 0U}};
    const pm_type bool_nodes[] = {{PM_N_BOOL_PROPERTY, 0U}};
    const pm_type str_nodes[] = {{PM_N_STR_PROPERTY, 0U}};
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type array_nodes[] = {{PM_N_ARRAY_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type set_nodes[] = {{PM_N_SET_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type map_nodes[] = {
        {PM_N_MAP_PROPERTY, 2U}, {PM_N_INT_PROPERTY, 0U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type optional_nodes[] = {{PM_N_OPTIONAL_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type byte_nodes[] = {{PM_N_BYTE_PROPERTY, 0U}};
    const pm_type enum_byte_nodes[] = {{PM_N_BYTE_PROPERTY, 1U}, {PM_N_ENUM_PATH, 0U}};

    pm_tag(&body, PM_N_FLAG, bool_nodes, 1U, 0x10U, 0, NULL, NULL, 0U, swapped);
    value.pos = 0U;
    pm_fstring(&value, "abc", swapped);
    pm_tag(&body, PM_N_LABEL, str_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_i32(&value, 5, swapped);
    pm_tag(&body, PM_N_COUNT, int_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    pm_terminator(&body, swapped);
    pm_tag(&stream, PM_N_OUTER, struct_nodes, 2U, 0U, 0, NULL, body.bytes, body.pos, swapped);

    value.pos = 0U;
    pm_i32(&value, 2, swapped);
    pm_i32(&value, 10, swapped);
    pm_i32(&value, 20, swapped);
    pm_tag(&stream, PM_N_NUMBERS, array_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_i32(&value, 0, swapped);
    pm_i32(&value, 2, swapped);
    pm_i32(&value, 4, swapped);
    pm_i32(&value, 5, swapped);
    pm_tag(&stream, PM_N_SET_VALUES, set_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_i32(&value, 1, swapped);
    pm_i32(&value, 99, swapped);
    pm_i32(&value, 1, swapped);
    pm_i32(&value, 7, swapped);
    pm_i32(&value, 8, swapped);
    pm_tag(&stream, PM_N_MAP_VALUE, map_nodes, 3U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_i32(&value, optional_present ? 1 : 0, swapped);
    if (optional_present) {
        pm_i32(&value, 33, swapped);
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
    return stream;
}

static int collect_int_children(const uasset_property_value* value, uint32_t parent, int32_t* out,
                                size_t capacity, size_t* out_count) {
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    if (uasset_property_value_get_node(value, parent, &info, NULL) != UASSET_OK) {
        return 0;
    }
    *out_count = 0U;
    uint32_t child = info.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info node;
        memset(&node, 0, sizeof(node));
        if (uasset_property_value_get_node(value, child, &node, NULL) != UASSET_OK) {
            return 0;
        }
        if (node.kind == UASSET_VALUE_INT32) {
            if (*out_count >= capacity) {
                return 0;
            }
            out[(*out_count)++] = node.numeric.value.i32;
        }
        child = node.next_sibling;
    }
    return 1;
}

static int collect_map_pairs(const uasset_property_value* value, uint32_t root, int32_t* keys,
                             int32_t* values, size_t capacity, size_t* out_count) {
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    if (uasset_property_value_get_node(value, root, &info, NULL) != UASSET_OK) {
        return 0;
    }
    *out_count = 0U;
    uint32_t child = info.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info node;
        memset(&node, 0, sizeof(node));
        if (uasset_property_value_get_node(value, child, &node, NULL) != UASSET_OK) {
            return 0;
        }
        if (node.kind == UASSET_VALUE_MAP_PAIR && node.first_child != UASSET_VALUE_NO_INDEX) {
            uasset_value_node_info key;
            uasset_value_node_info value_info;
            memset(&key, 0, sizeof(key));
            memset(&value_info, 0, sizeof(value_info));
            if (uasset_property_value_get_node(value, node.first_child, &key, NULL) != UASSET_OK ||
                uasset_property_value_get_node(value, key.next_sibling, &value_info, NULL) !=
                    UASSET_OK) {
                return 0;
            }
            if (key.kind != UASSET_VALUE_INT32 || value_info.kind != UASSET_VALUE_INT32 ||
                *out_count >= capacity) {
                return 0;
            }
            keys[*out_count] = key.numeric.value.i32;
            values[*out_count] = value_info.numeric.value.i32;
            ++*out_count;
        }
        child = node.next_sibling;
    }
    return 1;
}

static void test_containers(void) {
    const pm_wire stream = build_base_stream(0, 0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    /* Array replace/insert/remove. */
    {
        uasset_property_path_segment path[2] = {
            pm_field_segment("Numbers"),
            pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 1U)};
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        value.signed_integer = 25;
        uasset_property_mutation mutation =
            pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Numbers", &decoded, NULL));
        if (decoded != NULL) {
            int32_t values[8];
            size_t count = 0U;
            CHECK(collect_int_children(decoded, 0U, values, 8U, &count));
            CHECK(count == 2U && values[0] == 10 && values[1] == 25);
            uasset_property_value_release(decoded);
        }
        path[1].index = 1U;
        value.signed_integer = 15;
        mutation.operation = UASSET_PROPERTY_MUTATION_INSERT;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Numbers", &decoded, NULL));
        if (decoded != NULL) {
            int32_t values[8];
            size_t count = 0U;
            CHECK(collect_int_children(decoded, 0U, values, 8U, &count));
            CHECK(count == 3U && values[0] == 10 && values[1] == 15 && values[2] == 25);
            uasset_property_value_release(decoded);
        }
        path[1].index = 0U;
        mutation.operation = UASSET_PROPERTY_MUTATION_REMOVE;
        mutation.value = NULL;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Numbers", &decoded, NULL));
        if (decoded != NULL) {
            int32_t values[8];
            size_t count = 0U;
            CHECK(collect_int_children(decoded, 0U, values, 8U, &count));
            CHECK(count == 2U && values[0] == 15 && values[1] == 25);
            uasset_property_value_release(decoded);
        }
    }
    /* Set insert/replace/remove. */
    {
        uasset_property_path_segment path[2] = {
            pm_field_segment("SetValues"),
            pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 1U)};
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        value.signed_integer = 9;
        uasset_property_mutation mutation =
            pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_INSERT, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        path[1].index = 0U;
        value.signed_integer = 8;
        mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "SetValues", &decoded, NULL));
        if (decoded != NULL) {
            int32_t values[8];
            size_t count = 0U;
            CHECK(collect_int_children(decoded, 0U, values, 8U, &count));
            CHECK(count == 3U && values[0] == 8 && values[1] == 9 && values[2] == 5);
            uasset_property_value_release(decoded);
        }
        path[1].index = 2U;
        mutation.operation = UASSET_PROPERTY_MUTATION_REMOVE;
        mutation.value = NULL;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "SetValues", &decoded, NULL));
        if (decoded != NULL) {
            int32_t values[8];
            size_t count = 0U;
            CHECK(collect_int_children(decoded, 0U, values, 8U, &count));
            CHECK(count == 2U && values[0] == 8 && values[1] == 9);
            uasset_property_value_release(decoded);
        }
    }
    /* Map replace value/key, insert, duplicate refusal, remove. */
    {
        uasset_property_path_segment path[2] = {
            pm_field_segment("MapValue"),
            pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_MAP_VALUE, 0U)};
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        value.signed_integer = -3;
        uasset_property_mutation mutation =
            pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        path[1].kind = UASSET_PROPERTY_PATH_SEGMENT_MAP_KEY;
        value.signed_integer = 12;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "MapValue", &decoded, NULL));
        if (decoded != NULL) {
            int32_t keys[8];
            int32_t values[8];
            size_t count = 0U;
            CHECK(collect_map_pairs(decoded, 0U, keys, values, 8U, &count));
            CHECK(count == 1U && keys[0] == 12 && values[0] == -3);
            uasset_property_value_release(decoded);
        }
        /* Standard map insertion with independent key and value. */
        uasset_property_mutation_value key =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        uasset_property_mutation_value map_value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        key.signed_integer = 9;
        map_value.signed_integer = 10;
        uasset_property_mutation_value pair = pm_value(0U);
        pair.map_key = &key;
        pair.map_value = &map_value;
        path[1] = pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 1U);
        mutation.operation = UASSET_PROPERTY_MUTATION_INSERT;
        mutation.value = &pair;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "MapValue", &decoded, NULL));
        if (decoded != NULL) {
            int32_t keys[8];
            int32_t values[8];
            size_t count = 0U;
            CHECK(collect_map_pairs(decoded, 0U, keys, values, 8U, &count));
            CHECK(count == 2U && keys[0] == 12 && values[0] == -3 && keys[1] == 9 &&
                  values[1] == 10);
            uasset_property_value_release(decoded);
        }
        uint8_t before[32768];
        size_t before_size = 0U;
        CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));
        key.signed_integer = 12;
        CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        uint8_t after[32768];
        size_t after_size = 0U;
        CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
        CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);
        path[1] = pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 0U);
        mutation.operation = UASSET_PROPERTY_MUTATION_REMOVE;
        mutation.value = NULL;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "MapValue", &decoded, NULL));
        if (decoded != NULL) {
            int32_t keys[8];
            int32_t values[8];
            size_t count = 0U;
            CHECK(collect_map_pairs(decoded, 0U, keys, values, 8U, &count));
            CHECK(count == 1U && keys[0] == 9 && values[0] == 10);
            uasset_property_value_release(decoded);
        }
    }
    /* Optional set, nested value replace and unset. */
    {
        const uasset_property_path_segment path[] = {pm_field_segment("Opt")};
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        value.signed_integer = 77;
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_OPTIONAL_SET, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Opt", &decoded, NULL));
        if (decoded != NULL) {
            uasset_value_node_info root;
            memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(decoded, 0U, &root, NULL) == UASSET_OK);
            CHECK(root.kind == UASSET_VALUE_OPTIONAL && root.first_child != UASSET_VALUE_NO_INDEX);
            CHECK(pm_node_int32(decoded, root.first_child, 77));
            uasset_property_value_release(decoded);
        }
        const uasset_property_path_segment value_path[2] = {
            pm_field_segment("Opt"),
            pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_OPTIONAL_VALUE, 0U)};
        value.signed_integer = 88;
        mutation = pm_mutation(value_path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Opt", &decoded, NULL));
        if (decoded != NULL) {
            uasset_value_node_info root;
            memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(decoded, 0U, &root, NULL) == UASSET_OK);
            CHECK(root.first_child != UASSET_VALUE_NO_INDEX);
            CHECK(pm_node_int32(decoded, root.first_child, 88));
            uasset_property_value_release(decoded);
        }
        mutation = pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_OPTIONAL_UNSET, NULL);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Opt", &decoded, NULL));
        if (decoded != NULL) {
            uasset_value_node_info root;
            memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(decoded, 0U, &root, NULL) == UASSET_OK);
            CHECK(root.first_child == UASSET_VALUE_NO_INDEX || root.child_count == 0U);
            uasset_property_value_release(decoded);
        }
    }
    uasset_package_release(package);

    /* Nested array path: Array<Array<IntProperty>>. */
    {
        pm_wire stream;
        pm_wire value;
        memset(&stream, 0, sizeof(stream));
        memset(&value, 0, sizeof(value));
        const pm_type nested_nodes[] = {
            {PM_N_ARRAY_PROPERTY, 1U}, {PM_N_ARRAY_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
        pm_i32(&value, 1, 0);
        pm_i32(&value, 2, 0);
        pm_i32(&value, 4, 0);
        pm_i32(&value, 6, 0);
        pm_tag(&stream, PM_N_NUMBERS, nested_nodes, 3U, 0U, 0, NULL, value.bytes, value.pos, 0);
        pm_terminator(&stream, 0);
        uasset_package* nested_package = pm_make_package(&stream, &error);
        CHECK(nested_package != NULL);
        if (nested_package != NULL) {
            const uasset_property_path_segment path[] = {
                pm_field_segment("Numbers"),
                pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 0U),
                pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 1U)};
            uasset_property_mutation_value item =
                pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
            item.signed_integer = 9;
            uasset_property_mutation mutation =
                pm_mutation(path, 3U, UASSET_PROPERTY_MUTATION_REPLACE, &item);
            CHECK(apply_mutation(nested_package, &mutation, NULL, &error));
            uasset_property_value* decoded = NULL;
            CHECK(pm_decode_property_named(nested_package, 0U, "Numbers", &decoded, NULL));
            if (decoded != NULL) {
                uasset_value_node_info root;
                memset(&root, 0, sizeof(root));
                CHECK(uasset_property_value_get_node(decoded, 0U, &root, NULL) == UASSET_OK);
                CHECK(root.first_child != UASSET_VALUE_NO_INDEX);
                int32_t values[8];
                size_t count = 0U;
                CHECK(collect_int_children(decoded, root.first_child, values, 8U, &count));
                CHECK(count == 2U && values[0] == 4 && values[1] == 9);
                uasset_property_value_release(decoded);
            }
            uasset_package_release(nested_package);
        }
    }
}

static uasset_enum_schema GEnumSchema;
static uasset_enum_member GEnumMembers[2];

static uasset_status enum_resolver_callback(void* user_data, const char* enum_path,
                                            const uasset_enum_schema** out_schema,
                                            uasset_error* error) {
    (void)user_data;
    (void)error;
    if (enum_path == NULL || strcmp(enum_path, "EnumPath") != 0) {
        *out_schema = NULL;
        return UASSET_OK;
    }
    *out_schema = &GEnumSchema;
    return UASSET_OK;
}

static void put_i32_value(pm_wire* wire, int32_t value, int swapped) {
    pm_i32(wire, value, swapped);
}

static int collect_text_children(const uasset_property_value* value, uint32_t parent,
                                 size_t* out_count) {
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    if (uasset_property_value_get_node(value, parent, &info, NULL) != UASSET_OK) {
        return 0;
    }
    *out_count = 0U;
    if (info.kind == UASSET_VALUE_TEXT) {
        ++*out_count;
    }
    uint32_t child = info.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info node;
        memset(&node, 0, sizeof(node));
        if (uasset_property_value_get_node(value, child, &node, NULL) != UASSET_OK) {
            return 0;
        }
        if (node.kind == UASSET_VALUE_TEXT) {
            ++*out_count;
        }
        child = node.next_sibling;
    }
    return 1;
}

static pm_wire build_values_stream(int swapped) {
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type str_nodes[] = {{PM_N_STR_PROPERTY, 0U}};
    const pm_type utf8_nodes[] = {{PM_N_UTF8_STR_PROPERTY, 0U}};
    const pm_type ansi_nodes[] = {{PM_N_ANSI_STR_PROPERTY, 0U}};
    const pm_type name_nodes[] = {{PM_N_NAME_PROPERTY, 0U}};
    const pm_type byte_nodes[] = {{PM_N_BYTE_PROPERTY, 0U}};
    const pm_type enum_nodes[] = {{PM_N_BYTE_PROPERTY, 1U}, {PM_N_ENUM_PATH, 0U}};
    const pm_type object_nodes[] = {{PM_N_OBJECT_PROPERTY, 0U}};
    const pm_type lazy_nodes[] = {{PM_N_LAZY_OBJECT_PROPERTY, 0U}};
    const pm_type text_nodes[] = {{PM_N_TEXT_PROPERTY, 0U}};
    const pm_type delegate_nodes[] = {{PM_N_DELEGATE_PROPERTY, 0U}};
    const pm_type multicast_nodes[] = {{PM_N_MULTICAST_DELEGATE_PROPERTY, 0U}};
    const pm_type field_path_nodes[] = {{PM_N_FIELD_PATH_PROPERTY, 0U}};
    const pm_type soft_nodes[] = {{PM_N_SOFT_OBJECT_PROPERTY, 0U}};

    pm_fstring(&value, "old", swapped);
    pm_tag(&stream, PM_N_LABEL, str_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_fname_value(&value, PM_N_OTHER, swapped);
    pm_tag(&stream, PM_N_TARGET, name_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_compact_string(&value, "old8", swapped);
    pm_tag(&stream, PM_N_OTHER, utf8_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_compact_string(&value, "oldansi", swapped);
    pm_tag(&stream, PM_N_OUTER, ansi_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_u8(&value, 5U);
    pm_tag(&stream, PM_N_INNER, byte_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_fname_value(&value, PM_N_MUNICH, swapped);
    pm_tag(&stream, PM_N_ENUM_NAME, enum_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    put_i32_value(&value, 0, swapped);
    pm_tag(&stream, PM_N_COUNT, object_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    put_i32_value(&value, 0, swapped);
    pm_tag(&stream, PM_N_EXTRA, lazy_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_u32(&value, 0U, swapped);
    pm_u8(&value, 0xFFU);
    pm_tag(&stream, PM_N_NUMBERS, text_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    put_i32_value(&value, 0, swapped);
    pm_fname_value(&value, PM_N_NONE, swapped);
    pm_tag(&stream, PM_N_SET_VALUES, delegate_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos,
           swapped);
    value.pos = 0U;
    put_i32_value(&value, 0, swapped);
    pm_tag(&stream, PM_N_MAP_VALUE, multicast_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos,
           swapped);
    value.pos = 0U;
    put_i32_value(&value, 2, swapped);
    pm_name(&value, PM_N_OUTER, 0, swapped);
    pm_name(&value, PM_N_FLAG, 0, swapped);
    put_i32_value(&value, -1, swapped);
    pm_tag(&stream, PM_N_OPT, field_path_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_name(&value, PM_N_NONE, 0, swapped);
    pm_name(&value, PM_N_NONE, 0, swapped);
    put_i32_value(&value, 0, swapped);
    pm_tag(&stream, PM_N_PLAIN_BYTE, soft_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    pm_terminator(&stream, swapped);
    return stream;
}

static void test_value_kinds(void) {
    const pm_wire stream = build_values_stream(0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    /* String forms and name/plain byte. String resizing needs the proven object layout. */
    {
        uasset_property_path_segment path[1] = {pm_field_segment("Label")};
        uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_STRING);
        value.text = "same";
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        const uasset_status string_status = apply_status(package, &mutation, NULL);
        CHECK(string_status == UASSET_OK);
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Label", &decoded, NULL));
        if (decoded != NULL) {
            CHECK(pm_node_string(decoded, 0U, "same"));
            uasset_property_value_release(decoded);
        }
        path[0] = pm_field_segment("Target");
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_NAME);
        value.text = "Other";
        mutation = pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Target", &decoded, NULL));
        if (decoded != NULL) {
            uasset_string text = {0};
            CHECK(uasset_property_value_get_name_text(decoded, 0U, &text, NULL) == UASSET_OK);
            CHECK(pm_string_equals(&text, "Other"));
            uasset_property_value_release(decoded);
        }
        path[0] = pm_field_segment("Other");
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_UTF8_STRING);
        value.text = "hi8";
        mutation = pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        const uasset_status utf8_status = apply_status(package, &mutation, NULL);
        if (utf8_status != UASSET_OK) {
            fprintf(stderr, "utf8 status %d\n", (int)utf8_status);
        }
        CHECK(utf8_status == UASSET_OK);
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Other", &decoded, NULL));
        if (decoded != NULL) {
            CHECK(pm_node_string(decoded, 0U, "hi8"));
            uasset_property_value_release(decoded);
        }
        path[0] = pm_field_segment("Outer");
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_ANSI_STRING);
        value.text = "z";
        mutation = pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_status(package, &mutation, NULL) == UASSET_OK);
        path[0] = pm_field_segment("Inner");
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_UNSIGNED_INTEGER);
        value.unsigned_integer = 200;
        mutation = pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Inner", &decoded, NULL));
        if (decoded != NULL) {
            uasset_value_node_info node;
            memset(&node, 0, sizeof(node));
            CHECK(uasset_property_value_get_node(decoded, 0U, &node, NULL) == UASSET_OK);
            CHECK(node.kind == UASSET_VALUE_UINT8 && node.byte_value == 200U);
            uasset_property_value_release(decoded);
        }
    }
    /* Enum membership requires a resolver schema. */
    {
        const uasset_property_path_segment path[] = {pm_field_segment("EnumName")};
        uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_ENUM_NAME);
        value.text = "Munich";
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        uint8_t before[32768];
        size_t before_size = 0U;
        CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));
        CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_SCHEMA_UNRESOLVED);
        uint8_t after[32768];
        size_t after_size = 0U;
        CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
        CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);

        memset(&GEnumSchema, 0, sizeof(GEnumSchema));
        GEnumSchema.struct_size = (uint32_t)sizeof(GEnumSchema);
        GEnumMembers[0].name = "Munich";
        GEnumMembers[0].value = 1;
        GEnumMembers[1].name = "Berlin";
        GEnumMembers[1].value = 2;
        GEnumSchema.members = GEnumMembers;
        GEnumSchema.member_count = 2U;
        GEnumSchema.underlying_width = 1U;
        GEnumSchema.underlying_unsigned = 1U;
        uasset_property_mutation_context context;
        memset(&context, 0, sizeof(context));
        context.struct_size = (uint32_t)sizeof(context);
        context.enum_resolver = enum_resolver_callback;
        CHECK(apply_mutation(package, &mutation, &context, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "EnumName", &decoded, NULL));
        if (decoded != NULL) {
            uasset_string text = {0};
            CHECK(uasset_property_value_get_name_text(decoded, 0U, &text, NULL) == UASSET_OK);
            CHECK(pm_string_equals(&text, "Munich"));
            uasset_property_value_release(decoded);
        }
        value.text = "Munich|Berlin";
        CHECK(apply_status(package, &mutation, &context) != UASSET_OK);
        value.text = "MissingEntry";
        CHECK(apply_status(package, &mutation, &context) != UASSET_OK);
    }
    /* References: canonical path, null and lazy retarget refusal. */
    {
        uasset_property_path_segment path[1] = {pm_field_segment("Count")};
        uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_REFERENCE);
        /* The CoreUObject.Object import path is unambiguous in this fixture. */
        value.text = "/Script/CoreUObject.Object";
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_status(package, &mutation, NULL) == UASSET_OK);
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Count", &decoded, NULL));
        if (decoded != NULL) {
            uasset_string text = {0};
            CHECK(uasset_property_value_get_reference_path(decoded, 0U, &text, NULL) == UASSET_OK);
            CHECK(pm_string_equals(&text, "/Script/CoreUObject.Object"));
            uasset_property_value_release(decoded);
        }
        value.reference_is_null = 1U;
        value.text = NULL;
        CHECK(apply_status(package, &mutation, NULL) == UASSET_OK);
        decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Count", &decoded, NULL));
        if (decoded != NULL) {
            uasset_string text = {0};
            CHECK(uasset_property_value_get_reference_path(decoded, 0U, &text, NULL) == UASSET_OK);
            CHECK(text.length == 0U);
            uasset_string_release(&text);
            uasset_property_value_release(decoded);
        }
        path[0] = pm_field_segment("Extra");
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_REFERENCE);
        value.text = "/Script/CoreUObject.Object";
        mutation = pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        value.reference_is_null = 1U;
        value.text = NULL;
        CHECK(apply_status(package, &mutation, NULL) == UASSET_OK);
    }
    /* Text structured forms. */
    {
        const uasset_property_path_segment path[] = {pm_field_segment("Numbers")};
        uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_TEXT);
        value.text = "hello text";
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        const uasset_status text_status = apply_status(package, &mutation, NULL);
        if (text_status != UASSET_OK) {
            fprintf(stderr, "text status %d\n", (int)text_status);
        }
        CHECK(text_status == UASSET_OK);
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_TEXT_NONE);
        mutation.value = &value;
        const uasset_status none_status = apply_status(package, &mutation, NULL);
        if (none_status != UASSET_OK) {
            fprintf(stderr, "none status %d\n", (int)none_status);
        }
        CHECK(none_status == UASSET_OK);
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_TEXT_STRING_TABLE);
        value.text_table_name = "Label";
        value.text_table_key = "K";
        mutation.value = &value;
        const uasset_status table_status = apply_status(package, &mutation, NULL);
        if (table_status != UASSET_OK) {
            fprintf(stderr, "table status %d\n", (int)table_status);
        }
        CHECK(table_status == UASSET_OK);
        uasset_property_value* text_decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Numbers", &text_decoded, NULL));
        if (text_decoded != NULL) {
            size_t count = 0U;
            CHECK(collect_text_children(text_decoded, 0U, &count));
            CHECK(count == 1U);
            uasset_property_value_release(text_decoded);
        }
    }
    /* Delegate single and multicast unbound/bound payload-free. */
    {
        uasset_property_path_segment path[1] = {pm_field_segment("SetValues")};
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_UNBOUND);
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_status(package, &mutation, NULL) == UASSET_OK);
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_FUNCTION);
        value.text = "/Script/CoreUObject.Object:DelegateFunc";
        mutation.value = &value;
        CHECK(apply_status(package, &mutation, NULL) == UASSET_OK);
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "SetValues", &decoded, NULL));
        if (decoded != NULL) {
            uasset_value_node_info node;
            memset(&node, 0, sizeof(node));
            CHECK(uasset_property_value_get_node(decoded, 0U, &node, NULL) == UASSET_OK);
            CHECK(node.kind == UASSET_VALUE_DELEGATE);
            uasset_property_value_release(decoded);
        }
        path[0] = pm_field_segment("MapValue");
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_UNBOUND);
        mutation = pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_status(package, &mutation, NULL) == UASSET_OK);
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_FUNCTION);
        value.text = "/Script/CoreUObject.Object:DelegateFunc";
        mutation.value = &value;
        CHECK(apply_status(package, &mutation, NULL) == UASSET_OK);
    }
    /* Field path segment edit preserving stored owner and explicit owner errors. */
    {
        const uasset_property_path_segment path[] = {pm_field_segment("Opt")};
        uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_FIELD_PATH);
        value.text = "Outer.Flag";
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        value.text = "Outer.Missing";
        CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        value.text = "Flag";
        value.field_path_has_owner = 1U;
        value.field_path_owner = -2;
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        value.text = "Outer.";
        CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "Opt", &decoded, NULL));
        if (decoded != NULL) {
            uasset_value_node_info node;
            memset(&node, 0, sizeof(node));
            CHECK(uasset_property_value_get_node(decoded, 0U, &node, NULL) == UASSET_OK);
            CHECK(node.kind == UASSET_VALUE_FIELD_PATH);
            uasset_property_value_release(decoded);
        }
    }
    /* Soft path inline null and refused non-null inline retarget. */
    {
        const uasset_property_path_segment path[] = {pm_field_segment("PlainByte")};
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SOFT_REFERENCE);
        value.reference_is_null = 1U;
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
        CHECK(apply_mutation(package, &mutation, NULL, &error));
        uasset_property_value* decoded = NULL;
        CHECK(pm_decode_property_named(package, 0U, "PlainByte", &decoded, NULL));
        if (decoded != NULL) {
            uasset_value_node_info node;
            memset(&node, 0, sizeof(node));
            CHECK(uasset_property_value_get_node(decoded, 0U, &node, NULL) == UASSET_OK);
            CHECK(node.kind == UASSET_VALUE_SOFT_OBJECT_REF);
            uasset_property_value_release(decoded);
        }
        value.reference_is_null = 0U;
        value.text = "/Game/SoftPkg.SoftAsset";
        CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    }

    /* Transaction-backed table soft path selection and commit. */
    {
        uasset_package_transaction* transaction = NULL;
        CHECK(uasset_package_transaction_begin(package, &transaction, &error) == UASSET_OK);
        if (transaction != NULL) {
            /* Add the null entry first: every inline soft path in the export
             * must have a matching entry when the package transitions to table
             * storage. */
            uasset_transaction_soft_path_desc null_desc;
            memset(&null_desc, 0, sizeof(null_desc));
            null_desc.struct_size = (uint32_t)sizeof(null_desc);
            null_desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
            null_desc.package_name.index = PM_N_NONE;
            null_desc.asset_name.index = PM_N_NONE;
            null_desc.sub_path = "";
            uint32_t null_index = 0U;
            const uasset_status null_status = uasset_package_transaction_add_soft_object_path(
                transaction, &null_desc, &null_index, &error);
            if (null_status != UASSET_OK) {
                fprintf(stderr, "soft path null add error: %s\n", error.message);
            }
            CHECK(null_status == UASSET_OK);
            uasset_transaction_soft_path_desc desc;
            memset(&desc, 0, sizeof(desc));
            desc.struct_size = (uint32_t)sizeof(desc);
            desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
            desc.package_name.index = PM_N_SOFT_PKG;
            desc.asset_name.index = PM_N_SOFT_ASSET;
            desc.sub_path = "";
            uint32_t soft_index = 0U;
            const uasset_status add_status = uasset_package_transaction_add_soft_object_path(
                transaction, &desc, &soft_index, &error);
            if (add_status != UASSET_OK) {
                fprintf(stderr, "soft path add error: %s\n", error.message);
            }
            CHECK(add_status == UASSET_OK);
            uasset_package* staged = uasset_package_transaction_package(transaction);
            CHECK(staged != NULL);
            if (staged != NULL) {
                const uasset_property_path_segment path[] = {pm_field_segment("PlainByte")};
                uasset_property_mutation_value value =
                    pm_value(UASSET_PROPERTY_MUTATION_VALUE_SOFT_REFERENCE);
                value.text = "/Game/SoftPkg.SoftAsset";
                uasset_property_mutation mutation =
                    pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
                CHECK(apply_mutation(staged, &mutation, NULL, &error));
                uasset_property_value* decoded = NULL;
                CHECK(pm_decode_property_named(staged, 0U, "PlainByte", &decoded, NULL));
                if (decoded != NULL) {
                    uasset_string text = {0};
                    CHECK(uasset_property_value_get_reference_path(decoded, 0U, &text, NULL) ==
                          UASSET_OK);
                    CHECK(pm_string_equals(&text, "/Game/SoftPkg.SoftAsset"));
                    uasset_property_value_release(decoded);
                }
            }
            uint8_t* bytes = NULL;
            size_t size = 0U;
            CHECK(uasset_package_transaction_commit(transaction, NULL, &bytes, &size, &error) ==
                      UASSET_OK &&
                  bytes != NULL && size > 0U);
            uasset_buffer_release(bytes);
            uasset_package_transaction_release(transaction);
        }
    }
    uasset_package_release(package);
}

static void test_native_and_immutable_structs(void) {
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type str_nodes[] = {{PM_N_STR_PROPERTY, 0U}};
    (void)str_nodes;
    uasset_error error;
    memset(&error, 0, sizeof(error));

    /* Native fixed-shape struct leaf replacement and structural refusal. */
    {
        pm_wire stream;
        pm_wire value;
        memset(&stream, 0, sizeof(stream));
        memset(&value, 0, sizeof(value));
        const pm_type native_nodes[] = {
            {PM_N_STRUCT_PROPERTY, 1U}, {PM_N_VECTOR3F, 1U}, {PM_N_CORE, 0U}};
        pm_u32(&value, 0x3f800000U, 0); /* 1.0f */
        pm_u32(&value, 0x40000000U, 0); /* 2.0f */
        pm_u32(&value, 0x40600000U, 0); /* 3.5f */
        pm_tag(&stream, PM_N_TARGET, native_nodes, 3U, 0x08U, 0, NULL, value.bytes, value.pos, 0);
        pm_terminator(&stream, 0);
        uasset_package* package = pm_make_package(&stream, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            const uasset_property_path_segment path[] = {pm_field_segment("Target"),
                                                         pm_field_segment("X")};
            uasset_property_mutation_value replacement =
                pm_value(UASSET_PROPERTY_MUTATION_VALUE_FLOATING_POINT);
            replacement.floating_point = 7.25;
            uasset_property_mutation mutation =
                pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
            CHECK(apply_mutation(package, &mutation, NULL, &error));
            uasset_property_value* decoded = NULL;
            CHECK(pm_decode_property_named(package, 0U, "Target", &decoded, NULL));
            if (decoded != NULL) {
                uint32_t node = 0U;
                CHECK(pm_find_child_named(decoded, 0U, "X", &node));
                uasset_value_node_info info;
                memset(&info, 0, sizeof(info));
                CHECK(uasset_property_value_get_node(decoded, node, &info, NULL) == UASSET_OK);
                CHECK(info.kind == UASSET_VALUE_FLOAT && info.numeric.value.f32 == 7.25F);
                uasset_property_value_release(decoded);
            }
            uint8_t before[32768];
            size_t before_size = 0U;
            CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));
            mutation.operation = UASSET_PROPERTY_MUTATION_REMOVE;
            mutation.value = NULL;
            CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
            uint8_t after[32768];
            size_t after_size = 0U;
            CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
            CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);
            uasset_package_release(package);
        }
    }
    /* Caller immutable schema supplies identity and ordered field types. */
    {
        pm_wire stream;
        pm_wire value;
        memset(&stream, 0, sizeof(stream));
        memset(&value, 0, sizeof(value));
        const pm_type immutable_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_IMMUTABLE_STRUCT, 0U}};
        pm_i32(&value, 5, 0);
        pm_i32(&value, 6, 0);
        pm_tag(&stream, PM_N_TARGET, immutable_nodes, 2U, 0x08U, 0, NULL, value.bytes, value.pos,
               0);
        pm_terminator(&stream, 0);
        uasset_package* package = pm_make_package(&stream, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            uasset_value_type_desc field_type;
            memset(&field_type, 0, sizeof(field_type));
            field_type.struct_size = (uint32_t)sizeof(field_type);
            field_type.type_name = "IntProperty";
            uasset_struct_field_desc fields[2];
            memset(fields, 0, sizeof(fields));
            fields[0].struct_size = (uint32_t)sizeof(fields[0]);
            fields[0].array_dim = 1U;
            fields[0].field_name = "ImmutableField";
            fields[0].type = &field_type;
            fields[1].struct_size = (uint32_t)sizeof(fields[1]);
            fields[1].array_dim = 1U;
            fields[1].field_name = "ImmutableText";
            fields[1].type = &field_type;
            uasset_property_mutation_context context;
            memset(&context, 0, sizeof(context));
            context.struct_size = (uint32_t)sizeof(context);
            context.immutable_struct_name = "ImmutableStruct";
            context.immutable_fields = fields;
            context.immutable_field_count = 2U;
            const uasset_property_path_segment path[] = {pm_field_segment("Target"),
                                                         pm_field_segment("ImmutableText")};
            uasset_property_mutation_value replacement =
                pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
            replacement.signed_integer = 9;
            uasset_property_mutation mutation =
                pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
            CHECK(apply_status(package, &mutation, NULL) != UASSET_OK);
            context.immutable_struct_name = "Other";
            CHECK(apply_status(package, &mutation, &context) == UASSET_ERROR_SCHEMA_UNRESOLVED);
            context.immutable_struct_name = "ImmutableStruct";
            CHECK(apply_mutation(package, &mutation, &context, &error));
            /* Schema-backed immutable bodies decode through the immutable schema API. */
            uasset_tagged_property_list* immutable_list = NULL;
            uasset_object_property_frame immutable_frame;
            memset(&immutable_frame, 0, sizeof(immutable_frame));
            CHECK(uasset_package_read_export_properties(package, 0U, &immutable_frame,
                                                        &immutable_list, NULL) == UASSET_OK);
            uasset_property_value* decoded = NULL;
            if (immutable_list != NULL) {
                CHECK(uasset_package_decode_immutable_struct_value(package, &immutable_frame.stream,
                                                                   0U, fields, 2U, &decoded,
                                                                   &error) == UASSET_OK);
                uasset_tagged_property_list_release(immutable_list);
            }
            if (decoded != NULL) {
                uint32_t first = 0U;
                uint32_t second = 0U;
                CHECK(pm_find_child_named(decoded, 0U, "ImmutableField", &first));
                CHECK(pm_find_child_named(decoded, 0U, "ImmutableText", &second));
                CHECK(pm_node_int32(decoded, first, 5));
                CHECK(pm_node_int32(decoded, second, 9));
                uasset_property_value_release(decoded);
            }
            uasset_property_path_segment missing_path[2] = {pm_field_segment("Target"),
                                                            pm_field_segment("Missing")};
            uasset_property_mutation missing =
                pm_mutation(missing_path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
            CHECK(apply_status(package, &missing, &context) == UASSET_ERROR_INVALID_ARGUMENT);
            mutation.operation = UASSET_PROPERTY_MUTATION_REMOVE;
            mutation.value = NULL;
            CHECK(apply_status(package, &mutation, &context) == UASSET_ERROR_UNSUPPORTED_OPERATION);
            uasset_package_release(package);
        }
    }
    (void)int_nodes;
}

static void test_malformed_and_unsupported(void) {
    const pm_wire stream = build_base_stream(0, 0);
    const uint8_t* ptr = stream.bytes;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    /* Truncated stream fails closed. */
    {
        uasset_package* package = pm_make_package_from_stream(ptr, stream.pos - 2U, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            const uasset_property_path_segment path[] = {pm_field_segment("Count")};
            uasset_property_mutation_value value =
                pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
            value.signed_integer = 1;
            uasset_property_mutation mutation =
                pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
            const uasset_status status = apply_status(package, &mutation, NULL);
            CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY ||
                  status == UASSET_ERROR_MALFORMED_STRUCTURE);
            uasset_package_release(package);
        }
    }
    /* Skipped tag is not editable. */
    {
        pm_wire skipped;
        memset(&skipped, 0, sizeof(skipped));
        const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
        pm_tag(&skipped, PM_N_COUNT, int_nodes, 1U, 0x20U, 0, NULL, NULL, 0U, 0);
        pm_terminator(&skipped, 0);
        uasset_package* package = pm_make_package(&skipped, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            const uasset_property_path_segment path[] = {pm_field_segment("Count")};
            uasset_property_mutation_value value =
                pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
            value.signed_integer = 1;
            uasset_property_mutation mutation =
                pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
            CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
            uasset_package_release(package);
        }
    }
    /* A non-field root step is refused. */
    {
        uasset_package* package = pm_make_package(&stream, &error);
        CHECK(package != NULL);
        if (package != NULL) {
            uasset_property_path_segment path[1] = {
                pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 0U)};
            uasset_property_mutation_value value =
                pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
            value.signed_integer = 1;
            uasset_property_mutation mutation =
                pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
            CHECK(apply_status(package, &mutation, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
            uasset_package_release(package);
        }
    }
}

int main(void) {
    test_containers();
    test_value_kinds();
    test_native_and_immutable_structs();
    test_malformed_and_unsupported();
    if (GFailures != 0) {
        fprintf(stderr, "%d property mutation value check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.property.property_mutation_values\n");
    return 0;
}
