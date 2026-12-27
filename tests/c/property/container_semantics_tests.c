// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/container_semantics.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/string_containers.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/property/tagged_reconstruction_fixture.h"
typedef uasset_typed_container_schema_step step_t;
typedef uasset_typed_container_node node_t;

#define A UASSET_TYPED_CONTAINER_ARRAY
#define O UASSET_TYPED_CONTAINER_OPTIONAL
#define M UASSET_TYPED_CONTAINER_MAP
#define S UASSET_TYPED_CONTAINER_SET
#define P UASSET_TYPED_CONTAINER_MAP_PAIR
#define B UASSET_TYPED_CONTAINER_BOOL
#define I UASSET_TYPED_CONTAINER_NUMERIC
#define F UASSET_TYPED_CONTAINER_FSTRING
#define Y UASSET_TYPED_CONTAINER_BYTE
#define E UASSET_TYPED_CONTAINER_ENUM
#define R UASSET_TYPED_CONTAINER_OBJECT
#define D UASSET_TYPED_CONTAINER_SOFT_PATH
#define T UASSET_TYPED_CONTAINER_STRUCT
#define N(a) (sizeof(a) / sizeof((a)[0]))
#define OK(condition)                                                                              \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            return 0;                                                                              \
        }                                                                                          \
    } while (0)

static uint32_t word(uint8_t* out, uint32_t at, uint32_t value, int swapped) {
    for (uint32_t byte = 0U; byte < 4U; ++byte) {
        const uint32_t shift = swapped ? (3U - byte) : byte;
        out[at++] = (uint8_t)(value >> (8U * shift));
    }
    return at;
}

static int encode(const step_t* schema, size_t sc, const node_t* nodes, size_t nc, uint8_t sw,
                  const uasset_package* pkg, const uint8_t* expected, size_t size) {
    uint8_t* out = NULL;
    size_t got = 0U;
    uasset_error error = {0};
    const uasset_status status =
        uasset_encode_typed_container_value(pkg, schema, sc, nodes, nc, sw, &out, &got, &error);
    if (status != UASSET_OK) {
        fprintf(stderr, "encode failed: %d %s\n", (int)status, error.message);
        return 0;
    }
    const int same = got == size && memcmp(out, expected, size) == 0;
    if (!same)
        fprintf(stderr, "mismatch: got %zu want %zu\n", got, size);
    uasset_buffer_release(out);
    return same;
}

static int fail(const step_t* schema, size_t sc, const node_t* nodes, size_t nc, uint8_t sw,
                const uasset_package* pkg, uasset_status want) {
    uint8_t marker = 0xA9U;
    uint8_t* out = &marker;
    size_t got = 89U;
    uasset_error error = {0};
    const uasset_status status =
        uasset_encode_typed_container_value(pkg, schema, sc, nodes, nc, sw, &out, &got, &error);
    if (status != want)
        fprintf(stderr, "want status %d got %d: %s\n", (int)want, (int)status, error.message);
    return status == want && out == &marker && got == 89U && marker == 0xA9U;
}

static node_t int_node(int32_t v) {
    node_t n;
    memset(&n, 0, sizeof n);
    n.kind = I;
    n.value.numeric.kind = UASSET_NUMERIC_INT32;
    n.value.numeric.value.i32 = v;
    return n;
}

static int map_and_set_vectors(void) {
    const step_t map_schema[] = {{M, 0, 0, "MapProperty", NULL, NULL},
                                 {I, UASSET_NUMERIC_INT32, 0, NULL, NULL, NULL},
                                 {B, 0, 0, NULL, NULL, NULL}};
    const node_t one[] = {{.kind = M, .child_count = 1U},
                          {.kind = P, .child_count = 2U},
                          {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 1}}},
                          {.kind = B, .value.boolean = 1U}};
    const uint8_t le[] = {0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    const uint8_t be[] = {0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1};
    OK(encode(map_schema, N(map_schema), one, N(one), 0U, NULL, le, sizeof le));
    OK(encode(map_schema, N(map_schema), one, N(one), 1U, NULL, be, sizeof be));

    const node_t empty[] = {{.kind = M}};
    const uint8_t zero8[] = {0, 0, 0, 0, 0, 0, 0, 0};
    OK(encode(map_schema, N(map_schema), empty, 1U, 0U, NULL, zero8, sizeof zero8));
    const node_t sentinel[] = {
        {.kind = M, .flags = UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL}};
    const uint8_t sentinel_le[] = {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0};
    OK(encode(map_schema, N(map_schema), sentinel, 1U, 0U, NULL, sentinel_le, sizeof sentinel_le));

    const step_t int_map[] = {{M, 0, 0, "MapProperty", NULL, NULL},
                              {I, UASSET_NUMERIC_INT32, 0, NULL, NULL, NULL},
                              {I, UASSET_NUMERIC_INT32, 0, NULL, NULL, NULL}};
    const node_t removed[] = {{.kind = M, .child_count = 2U},
                              {.kind = I,
                               .member_flags = UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL,
                               .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 9}}},
                              {.kind = P, .child_count = 2U},
                              {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 1}}},
                              {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 2}}}};
    const uint8_t removed_le[] = {1, 0, 0, 0, 9, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0};
    OK(encode(int_map, N(int_map), removed, N(removed), 0U, NULL, removed_le, sizeof removed_le));
    const node_t sentinel_with_key[] = {
        {.kind = M, .flags = UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL, .child_count = 1U},
        {.kind = I,
         .member_flags = UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL,
         .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 1}}}};
    OK(fail(int_map, N(int_map), sentinel_with_key, 2U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));

    const step_t set_schema[] = {{S, 0, 0, "SetProperty", NULL, NULL},
                                 {I, UASSET_NUMERIC_INT32, 0, NULL, NULL, NULL}};
    const node_t empty_set[] = {{.kind = S}};
    OK(encode(set_schema, N(set_schema), empty_set, 1U, 0U, NULL, zero8, sizeof zero8));
    const node_t one_set[] = {{.kind = S, .child_count = 1U},
                              {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 7}}}};
    const uint8_t set_le[] = {0, 0, 0, 0, 1, 0, 0, 0, 7, 0, 0, 0};
    OK(encode(set_schema, N(set_schema), one_set, 2U, 0U, NULL, set_le, sizeof set_le));
    const node_t set_delta[] = {{.kind = S, .child_count = 2U},
                                {.kind = I,
                                 .member_flags = UASSET_TYPED_CONTAINER_NODE_SET_REMOVAL,
                                 .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 3}}},
                                {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 4}}}};
    const uint8_t set_delta_le[] = {1, 0, 0, 0, 3, 0, 0, 0, 1, 0, 0, 0, 4, 0, 0, 0};
    OK(encode(set_schema, N(set_schema), set_delta, N(set_delta), 0U, NULL, set_delta_le,
              sizeof set_delta_le));
    /* A Set element kept in the elements list ignores no membership bits. */
    node_t bad_set[2] = {
        {.kind = S, .child_count = 1U},
        {.kind = I, .member_flags = 2U, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 1}}}};
    OK(fail(set_schema, N(set_schema), bad_set, 2U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    return 1;
}

static int nesting_and_optional_vectors(void) {
    const step_t opt_schema[] = {{O, 0, 0, "OptionalProperty", NULL, NULL},
                                 {I, UASSET_NUMERIC_INT32, 0, NULL, NULL, NULL}};
    const node_t unset[] = {{.kind = O}};
    const uint8_t zero4[] = {0, 0, 0, 0};
    OK(encode(opt_schema, N(opt_schema), unset, 1U, 0U, NULL, zero4, 4U));
    const node_t set[] = {{.kind = O, .child_count = 1U},
                          {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 42}}}};
    const uint8_t set_le[] = {1, 0, 0, 0, 42, 0, 0, 0};
    OK(encode(opt_schema, N(opt_schema), set, 2U, 0U, NULL, set_le, sizeof set_le));

    const step_t deep[] = {{A, 0, 0, "ArrayProperty", NULL, NULL},
                           {M, 0, 0, "MapProperty", NULL, NULL},
                           {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL},
                           {S, 0, 0, "SetProperty", NULL, NULL},
                           {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL}};
    const node_t deep_nodes[] = {{.kind = A, .child_count = 1U},
                                 {.kind = M, .child_count = 1U},
                                 {.kind = P, .child_count = 2U},
                                 {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 5}}},
                                 {.kind = S}};
    const uint8_t deep_le[] = {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0,
                               5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    OK(encode(deep, N(deep), deep_nodes, N(deep_nodes), 0U, NULL, deep_le, sizeof deep_le));

    const step_t opt_array[] = {{O, 0, 0, "OptionalProperty", NULL, NULL},
                                {A, 0, 0, "ArrayProperty", NULL, NULL},
                                {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL}};
    const node_t present_empty[] = {{.kind = O, .child_count = 1U}, {.kind = A}};
    const uint8_t present_le[] = {1, 0, 0, 0, 0, 0, 0, 0};
    OK(encode(opt_array, N(opt_array), present_empty, 2U, 0U, NULL, present_le, sizeof present_le));
    const node_t opt_two[] = {{.kind = O, .child_count = 2U}, {.kind = A}, {.kind = A}};
    OK(fail(opt_array, N(opt_array), opt_two, 3U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    return 1;
}

static int override_vectors(void) {
    const step_t schema[] = {
        {A, 0, UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD, "ArrayProperty", NULL, NULL},
        {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL}};
    const node_t replaced[] = {{.kind = A, .child_count = 2U},
                               {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 1}}},
                               {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 2}}}};
    const uint8_t replaced_le[] = {2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0};
    uasset_package* package = uasset_package_create(NULL);
    OK(package != NULL);
    OK(encode(schema, N(schema), replaced, N(replaced), 0U, package, replaced_le,
              sizeof replaced_le));
    const node_t delta[] = {
        {.kind = A, .flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA, .child_count = 4U},
        {.kind = I,
         .member_flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED,
         .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 1}}},
        {.kind = I,
         .member_flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_MODIFIED,
         .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 2}}},
        {.kind = I,
         .member_flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED,
         .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 3}}},
        {.kind = I,
         .member_flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_ADDED,
         .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 4}}}};
    const uint8_t delta_le[] = {0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 2, 0,
                                0,    0,    1,    0,    0, 0, 3, 0, 0, 0, 1, 0, 0, 0, 4, 0, 0, 0};
    OK(encode(schema, N(schema), delta, N(delta), 0U, package, delta_le, sizeof delta_le));
    const step_t omit_schema[] = {{A, 0,
                                   UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD |
                                       UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED,
                                   "ArrayProperty", NULL, NULL},
                                  {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL}};
    node_t no_shadow[4] = {delta[0], delta[1], delta[2], delta[4]};
    no_shadow[0].child_count = 3U;
    const uint8_t no_shadow_le[] = {0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0,
                                    0,    0,    2,    0,    0, 0, 1, 0, 0, 0, 4, 0, 0, 0};
    OK(encode(omit_schema, N(omit_schema), no_shadow, 4U, 0U, package, no_shadow_le,
              sizeof no_shadow_le));
    OK(fail(omit_schema, N(omit_schema), delta, N(delta), 0U, package,
            UASSET_ERROR_INVALID_ARGUMENT));
    const step_t map_schema[] = {
        {M, 0, UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD, "MapProperty", NULL, NULL},
        {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL},
        {B, 0, 0, "BoolProperty", NULL, NULL}};
    const node_t map_delta[] = {
        {.kind = M, .flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA, .child_count = 4U},
        {.kind = I,
         .member_flags =
             UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL | UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED,
         .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 1}}},
        {.kind = P,
         .member_flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_MODIFIED,
         .child_count = 2U},
        {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 2}}},
        {.kind = B, .value.boolean = 1U},
        {.kind = P,
         .member_flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED,
         .child_count = 2U},
        {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 3}}},
        {.kind = B, .value.boolean = 0U},
        {.kind = P, .member_flags = UASSET_TYPED_CONTAINER_NODE_OVERRIDE_ADDED, .child_count = 2U},
        {.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 4}}},
        {.kind = B, .value.boolean = 1U}};
    const uint8_t map_delta_le[] = {0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0, 1, 0, 0, 0, 1,
                                    0,    0,    0,    2,    0, 0, 0, 1, 1, 0, 0, 0, 3,
                                    0,    0,    0,    0,    1, 0, 0, 0, 4, 0, 0, 0, 1};
    OK(encode(map_schema, N(map_schema), map_delta, N(map_delta), 0U, package, map_delta_le,
              sizeof map_delta_le));

    /* Decode and re-encode both override record shapes; structural edits are refused. */
    uint8_t* out = NULL;
    size_t size = 0U;
    uasset_error error = {0};
    uasset_status status = uasset_transform_typed_container_value(
        package, schema, N(schema), delta_le, sizeof delta_le, 0U,
        UASSET_TYPED_CONTAINER_EDIT_REPLACE_ROOT, 0U, 0U, 0U, delta, N(delta), &out, &size, &error);
    OK(status == UASSET_OK && out != NULL && size == sizeof delta_le &&
       memcmp(out, delta_le, size) == 0);
    uasset_buffer_release(out);
    out = NULL;
    const size_t delta_size = size;
    status = uasset_transform_typed_container_value(
        package, schema, N(schema), delta_le, sizeof delta_le, 0U,
        UASSET_TYPED_CONTAINER_EDIT_CLEAR, 0U, 0U, 0U, NULL, 0U, &out, &size, &error);
    OK(status == UASSET_ERROR_UNSUPPORTED_OPERATION && out == NULL && size == delta_size);
    status = uasset_transform_typed_container_value(
        package, map_schema, N(map_schema), map_delta_le, sizeof map_delta_le, 0U,
        UASSET_TYPED_CONTAINER_EDIT_REPLACE_ROOT, 0U, 0U, 0U, map_delta, N(map_delta), &out, &size,
        &error);
    OK(status == UASSET_OK && out != NULL && size == sizeof map_delta_le &&
       memcmp(out, map_delta_le, size) == 0);
    uasset_buffer_release(out);
    out = NULL;
    const size_t map_size = size;
    status = uasset_transform_typed_container_value(
        package, map_schema, N(map_schema), map_delta_le, sizeof map_delta_le, 0U,
        UASSET_TYPED_CONTAINER_EDIT_INSERT, 0U, 0U, 0U, delta, N(delta), &out, &size, &error);
    OK(status == UASSET_ERROR_UNSUPPORTED_OPERATION && out == NULL && size == map_size);
    uasset_package_release(package);
    return 1;
}

static int leaf_vectors(void) {
    uasset_package* package = uasset_package_create(NULL);
    OK(package != NULL);
    uint32_t index = 0U;
    OK(uasset_package_add_name(package, "EValue", &index, NULL) == UASSET_OK && index == 1U);
    uasset_import_info import;
    memset(&import, 0, sizeof import);
    import.class_package.index = 0;
    import.class_name.index = 1;
    import.object_name.index = 0;
    OK(uasset_package_add_import(package, &import, &index, NULL) == UASSET_OK);
    uasset_export_info entry;
    memset(&entry, 0, sizeof entry);
    entry.class_index = -1;
    entry.object_name.index = 1;
    entry.first_export_dependency = -1;
    OK(uasset_package_add_export(package, &entry, NULL, 0U, &index, NULL) == UASSET_OK);

    const step_t byte_schema[] = {{A, 0, 0, NULL, NULL, NULL},
                                  {Y, 0, 0, "ByteProperty", NULL, NULL}};
    const node_t bytes[] = {{.kind = A, .child_count = 2U},
                            {.kind = Y, .value.byte = 0x7FU},
                            {.kind = Y, .value.byte = 0xFFU}};
    const uint8_t byte_le[] = {2, 0, 0, 0, 0x7F, 0xFF};
    OK(encode(byte_schema, N(byte_schema), bytes, N(bytes), 0U, NULL, byte_le, sizeof byte_le));

    const step_t enum_byte_schema[] = {
        {A, 0, 0, NULL, NULL, NULL},
        {Y, 0, UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM, "ByteProperty", NULL, NULL}};
    const node_t enum_byte[] = {{.kind = A, .child_count = 1U}, {.kind = Y, .value.name = {1, -2}}};
    uint8_t enum_le[12] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    word(enum_le, word(enum_le, 4U, 1U, 0), UINT32_MAX - 1U, 0);
    OK(encode(enum_byte_schema, N(enum_byte_schema), enum_byte, N(enum_byte), 0U, package, enum_le,
              sizeof enum_le));

    const step_t enum_schema[] = {{O, 0, 0, NULL, NULL, NULL},
                                  {E, 0, 0, "EnumProperty", NULL, NULL}};
    const node_t enum_node[] = {{.kind = O, .child_count = 1U}, {.kind = E, .value.name = {1, 0}}};
    const uint8_t enum_opt_le[] = {1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
    OK(encode(enum_schema, N(enum_schema), enum_node, N(enum_node), 0U, package, enum_opt_le,
              sizeof enum_opt_le));

    const step_t object_schema[] = {{A, 0, 0, NULL, NULL, NULL},
                                    {R, 0, 0, "ObjectProperty", NULL, NULL}};
    const node_t objects[] = {{.kind = A, .child_count = 3U},
                              {.kind = R, .value.package_index = 0},
                              {.kind = R, .value.package_index = 1},
                              {.kind = R, .value.package_index = -1}};
    const uint8_t object_le[] = {3, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
    OK(encode(object_schema, N(object_schema), objects, N(objects), 0U, package, object_le,
              sizeof object_le));
    node_t bad_object[2] = {{.kind = A, .child_count = 1U}, {.kind = R, .value.package_index = 2}};
    OK(fail(object_schema, N(object_schema), bad_object, 2U, 0U, package,
            UASSET_ERROR_INVALID_ARGUMENT));

    /* FString leaf with a known wire sequence: ANSI "A" is length 2 + NUL. */
    const uint8_t ansi[] = {0x41};
    const uasset_fstring_view view = {.form = UASSET_FSTRING_ANSI, .units = 1U, .ansi = ansi};
    uasset_fstring_value* text = NULL;
    OK(uasset_fstring_create(&view, &text, NULL) == UASSET_OK);
    const step_t str_schema[] = {{A, 0, 0, NULL, NULL, NULL}, {F, 0, 0, "StrProperty", NULL, NULL}};
    const node_t strings[] = {{.kind = A, .child_count = 1U}, {.kind = F, .value.fstring = text}};
    const uint8_t str_le[] = {1, 0, 0, 0, 2, 0, 0, 0, 0x41, 0};
    OK(encode(str_schema, N(str_schema), strings, N(strings), 0U, NULL, str_le, sizeof str_le));
    uasset_fstring_release(text);

    uasset_package_release(package);
    return 1;
}

static uint8_t* transform(const step_t* schema, size_t sc, const uint8_t* original, size_t os,
                          uint32_t op, uint32_t target, uint32_t position, uint32_t flags,
                          const node_t* nodes, size_t nc, size_t* out_size, uasset_status* status) {
    uint8_t* out = NULL;
    size_t size = 0U;
    uasset_error error = {0};
    *status =
        uasset_transform_typed_container_value(NULL, schema, sc, original, os, 0U, op, target,
                                               position, flags, nodes, nc, &out, &size, &error);
    *out_size = size;
    return out;
}

static int transform_vectors(void) {
    const step_t schema[] = {{A, 0, 0, "ArrayProperty", NULL, NULL},
                             {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL}};
    const uint8_t original[] = {2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0};
    const node_t nine[] = {{.kind = I, .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 9}}}};
    size_t size = 0U;
    uasset_status status = UASSET_OK;
    uint8_t* out =
        transform(schema, N(schema), original, sizeof original, UASSET_TYPED_CONTAINER_EDIT_INSERT,
                  0U, 2U, 0U, nine, 1U, &size, &status);
    const uint8_t inserted[] = {3, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 9, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof inserted &&
       memcmp(out, inserted, size) == 0);
    uasset_buffer_release(out);

    out = transform(schema, N(schema), original, sizeof original,
                    UASSET_TYPED_CONTAINER_EDIT_REMOVE, 0U, 0U, 0U, NULL, 0U, &size, &status);
    const uint8_t removed[] = {1, 0, 0, 0, 2, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof removed &&
       memcmp(out, removed, size) == 0);
    uasset_buffer_release(out);

    out = transform(schema, N(schema), original, sizeof original,
                    UASSET_TYPED_CONTAINER_EDIT_REPLACE, 0U, 1U, 0U, nine, 1U, &size, &status);
    const uint8_t replaced[] = {2, 0, 0, 0, 1, 0, 0, 0, 9, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof replaced &&
       memcmp(out, replaced, size) == 0);
    uasset_buffer_release(out);

    out = transform(schema, N(schema), original, sizeof original,
                    UASSET_TYPED_CONTAINER_EDIT_RESIZE, 0U, 4U, 0U, nine, 1U, &size, &status);
    const uint8_t grown[] = {4, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 9, 0, 0, 0, 9, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof grown && memcmp(out, grown, size) == 0);
    uasset_buffer_release(out);

    out = transform(schema, N(schema), original, sizeof original,
                    UASSET_TYPED_CONTAINER_EDIT_RESIZE, 0U, 1U, 0U, NULL, 0U, &size, &status);
    const uint8_t shrunk[] = {1, 0, 0, 0, 1, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof shrunk &&
       memcmp(out, shrunk, size) == 0);
    uasset_buffer_release(out);

    out = transform(schema, N(schema), original, sizeof original, UASSET_TYPED_CONTAINER_EDIT_CLEAR,
                    0U, 0U, 0U, NULL, 0U, &size, &status);
    const uint8_t empty[] = {0, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == 4U && memcmp(out, empty, 4U) == 0);
    uasset_buffer_release(out);

    const node_t root_nodes[] = {{.kind = A, .child_count = 1U}, nine[0]};
    out = transform(schema, N(schema), original, sizeof original,
                    UASSET_TYPED_CONTAINER_EDIT_REPLACE_ROOT, 0U, 0U, 0U, root_nodes, 2U, &size,
                    &status);
    const uint8_t root_le[] = {1, 0, 0, 0, 9, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof root_le &&
       memcmp(out, root_le, size) == 0);
    uasset_buffer_release(out);

    /* Member flags are rejected when targeting a plain array element. */
    const node_t tagged_nine[] = {{.kind = I,
                                   .member_flags = UASSET_TYPED_CONTAINER_NODE_SET_REMOVAL,
                                   .value.numeric = {UASSET_NUMERIC_INT32, {.i32 = 9}}}};
    out =
        transform(schema, N(schema), original, sizeof original, UASSET_TYPED_CONTAINER_EDIT_INSERT,
                  0U, 0U, 0U, tagged_nine, 1U, &size, &status);
    OK(status == UASSET_ERROR_INVALID_ARGUMENT && out == NULL && size == 0U);

    const step_t opt[] = {{O, 0, 0, "OptionalProperty", NULL, NULL},
                          {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL}};
    const uint8_t unset[] = {0, 0, 0, 0};
    out = transform(opt, N(opt), unset, 4U, UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_SET, 0U, 0U, 0U,
                    nine, 1U, &size, &status);
    const uint8_t opt_set[] = {1, 0, 0, 0, 9, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof opt_set &&
       memcmp(out, opt_set, size) == 0);
    uasset_buffer_release(out);
    out =
        transform(opt, N(opt), opt_set, sizeof opt_set, UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET,
                  0U, 0U, 0U, NULL, 0U, &size, &status);
    OK(status == UASSET_OK && out != NULL && size == 4U && memcmp(out, unset, 4U) == 0);
    uasset_buffer_release(out);

    /* Set removal-list insert and Map sentinel replacement via transform. */
    const step_t set_schema[] = {{S, 0, 0, "SetProperty", NULL, NULL},
                                 {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL}};
    const uint8_t set_empty[] = {0, 0, 0, 0, 0, 0, 0, 0};
    out = transform(set_schema, N(set_schema), set_empty, sizeof set_empty,
                    UASSET_TYPED_CONTAINER_EDIT_INSERT, 0U, 0U,
                    UASSET_TYPED_CONTAINER_EDIT_FLAG_REMOVAL_LIST, nine, 1U, &size, &status);
    const uint8_t set_removed[] = {1, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof set_removed &&
       memcmp(out, set_removed, size) == 0);
    /* The same removal key is preserved by an unrelated element insertion. */
    uint8_t* grown_set =
        transform(set_schema, N(set_schema), out, size, UASSET_TYPED_CONTAINER_EDIT_INSERT, 0U, 0U,
                  0U, nine, 1U, &size, &status);
    uasset_buffer_release(out);
    const uint8_t set_both[] = {1, 0, 0, 0, 9, 0, 0, 0, 1, 0, 0, 0, 9, 0, 0, 0};
    OK(status == UASSET_OK && grown_set != NULL && size == sizeof set_both &&
       memcmp(grown_set, set_both, size) == 0);
    uasset_buffer_release(grown_set);

    const step_t map_schema[] = {{M, 0, 0, "MapProperty", NULL, NULL},
                                 {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL},
                                 {I, UASSET_NUMERIC_INT32, 0, "IntProperty", NULL, NULL}};
    const uint8_t map_one[] = {0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0};
    out = transform(map_schema, N(map_schema), map_one, sizeof map_one,
                    UASSET_TYPED_CONTAINER_EDIT_CLEAR, 0U, 0U, 0U, NULL, 0U, &size, &status);
    const uint8_t map_empty[] = {0, 0, 0, 0, 0, 0, 0, 0};
    OK(status == UASSET_OK && out != NULL && size == sizeof map_empty &&
       memcmp(out, map_empty, size) == 0);
    uasset_buffer_release(out);

    /* Malformed inputs fail atomically. */
    const uint8_t negative[] = {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0};
    uint8_t marker = 0x5AU;
    uint8_t* bad = &marker;
    size_t bad_size = 77U;
    OK(uasset_transform_typed_container_value(NULL, schema, N(schema), negative, sizeof negative,
                                              0U, UASSET_TYPED_CONTAINER_EDIT_CLEAR, 0U, 0U, 0U,
                                              NULL, 0U, &bad, &bad_size,
                                              NULL) == UASSET_ERROR_MALFORMED_PROPERTY &&
       bad == &marker && bad_size == 77U && marker == 0x5AU);
    const uint8_t trailing[] = {2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 0};
    OK(uasset_transform_typed_container_value(NULL, schema, N(schema), trailing, sizeof trailing,
                                              0U, UASSET_TYPED_CONTAINER_EDIT_CLEAR, 0U, 0U, 0U,
                                              NULL, 0U, &bad, &bad_size,
                                              NULL) == UASSET_ERROR_MALFORMED_PROPERTY &&
       bad == &marker && bad_size == 77U && marker == 0x5AU);
    const uint8_t bad_bool[] = {1, 0, 0, 0, 2};
    const step_t bool_schema[] = {{A, 0, 0, NULL, NULL, NULL}, {B, 0, 0, NULL, NULL, NULL}};
    OK(uasset_transform_typed_container_value(
           NULL, bool_schema, N(bool_schema), bad_bool, sizeof bad_bool, 0U,
           UASSET_TYPED_CONTAINER_EDIT_CLEAR, 0U, 0U, 0U, NULL, 0U, &bad, &bad_size,
           NULL) == UASSET_ERROR_MALFORMED_PROPERTY &&
       bad == &marker && bad_size == 77U && marker == 0x5AU);
    return 1;
}

static uasset_package* fresh_fixture(const recon_bytes* body) {
    uasset_package* source = uasset_package_create(NULL);
    uint8_t* bytes = NULL;
    size_t extent = 0U;
    uasset_package* package = NULL;
    if (source != NULL && re_add_exports(source, body, NULL, 0U) == UASSET_OK &&
        uasset_package_write_memory(source, NULL, &bytes, &extent, NULL) == UASSET_OK) {
        uasset_open_options options;
        uasset_open_options_init(&options);
        options.verify_saved_hash = 1U;
        package = uasset_package_open_memory(bytes, extent, &options, NULL);
    }
    uasset_package_release(source);
    uasset_buffer_release(bytes);
    return package;
}

static int package_edit_vectors(void) {
    const recon_bytes old = re_nested_value("old", 0);
    const recon_bytes body = re_export(&old, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* package = fresh_fixture(&body);
    OK(package != NULL);
    const uasset_tagged_stream_range range = {
        .export_index = 0U, .offset = 0U, .length = (size_t)body.script_end, .class_stream = 1U};
    const node_t insert_unset[] = {{.kind = O}};
    uasset_error error = {0};
    const uasset_status edited = uasset_package_edit_container_value(
        package, &range, 0U, NULL, UASSET_TYPED_CONTAINER_EDIT_INSERT, 0U, 0U, 0U, insert_unset, 1U,
        &error);
    if (edited != UASSET_OK)
        fprintf(stderr, "edit failed: %d %s\n", (int)edited, error.message);
    OK(edited == UASSET_OK);

    uint8_t* saved = NULL;
    size_t saved_size = 0U;
    OK(uasset_package_write_memory(package, NULL, &saved, &saved_size, NULL) == UASSET_OK);
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1U;
    uasset_package* reopened = uasset_package_open_memory(saved, saved_size, &options, NULL);
    OK(reopened != NULL);
    const uasset_tagged_stream_range after = {.export_index = 0U,
                                              .offset = 0U,
                                              .length = (size_t)body.script_end + 4U,
                                              .class_stream = 1U};
    uasset_string_container* snapshot = NULL;
    OK(uasset_package_read_string_container(reopened, &after, 0U, &snapshot, NULL) == UASSET_OK);
    OK(uasset_string_container_count(snapshot) == 6U);
    uasset_string_container_node_info root = {0};
    OK(uasset_string_container_get(snapshot, 0U, &root, NULL) == UASSET_OK &&
       root.layout.kind == UASSET_FIXED_CONTAINER_ARRAY && root.layout.child_count == 3U);
    uasset_string_container_node_info node = {0};
    OK(uasset_string_container_get(snapshot, 1U, &node, NULL) == UASSET_OK &&
       node.layout.kind == UASSET_FIXED_CONTAINER_OPTIONAL && node.layout.child_count == 0U);
    OK(uasset_string_container_get(snapshot, 2U, &node, NULL) == UASSET_OK &&
       node.layout.kind == UASSET_FIXED_CONTAINER_OPTIONAL && node.layout.child_count == 1U);
    OK(uasset_string_container_get(snapshot, 5U, &node, NULL) == UASSET_OK &&
       node.layout.kind == UASSET_FIXED_CONTAINER_OPTIONAL && node.layout.child_count == 0U);
    uasset_string_container_release(snapshot);

    /* A sibling value after the target remains readable through the moved stream. */
    const uint8_t* payload = NULL;
    size_t payload_size = 0U;
    OK(uasset_package_get_export_payload(reopened, 0U, &payload, &payload_size, NULL) == UASSET_OK);
    uasset_buffer_release(saved);
    uasset_package_release(reopened);

    /* Unknown or unsupported edits fail without mutating the package. */
    const uint8_t* before = NULL;
    size_t before_size = 0U;
    OK(uasset_package_get_export_payload(package, 0U, &before, &before_size, NULL) == UASSET_OK);
    const uint8_t* before_copy = (const uint8_t*)malloc(before_size);
    OK(before_copy != NULL);
    memcpy((void*)before_copy, before, before_size);
    const node_t bad_target[] = {{.kind = O}};
    const uasset_tagged_stream_range stale = {
        .export_index = 0U, .offset = 0U, .length = (size_t)body.script_end, .class_stream = 1U};
    OK(uasset_package_edit_container_value(package, &stale, 0U, NULL,
                                           UASSET_TYPED_CONTAINER_EDIT_INSERT, 0U, 0U, 0U,
                                           bad_target, 1U, &error) != UASSET_OK);
    const uint8_t* after_stale = NULL;
    size_t after_stale_size = 0U;
    OK(uasset_package_get_export_payload(package, 0U, &after_stale, &after_stale_size, NULL) ==
       UASSET_OK);
    OK(after_stale_size == before_size && memcmp(after_stale, before_copy, before_size) == 0);
    free((void*)before_copy);
    uasset_package_release(package);
    return 1;
}

int main(void) {
    return map_and_set_vectors() && nesting_and_optional_vectors() && override_vectors() &&
                   leaf_vectors() && transform_vectors() && package_edit_vectors()
               ? 0
               : 1;
}
