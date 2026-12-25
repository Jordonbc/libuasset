#include <libuasset/advanced/property/string_containers.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum wire_name {
    NONE,
    CORE,
    PACKAGE,
    CLASS,
    OBJECT,
    ASSET,
    PROPERTY,
    ARRAY,
    SET,
    MAP,
    OPTIONAL,
    INT,
    FLOAT,
    BLOB,
    BOOL,
    NAME,
    STR
};

enum {
    PREFIX = 1,
    NONE_WIDTH = 8,
    TAG_FIXED_WIDTH = 13,
    TYPE_NODE_WIDTH = 12,
    SAVED_HASH_START = 24,
    SAVED_HASH_WIDTH = 20,
    EXP = 0
};
static int GFailures;

#define CHECK(value)                                                                               \
    do {                                                                                           \
        if (!(value)) {                                                                            \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value);                                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

typedef struct test_schema_node {
    uint32_t name;
    uint32_t child_count;
} test_schema_node;

typedef struct test_package {
    lu_package* package;
    uint8_t* export_data;
    size_t export_size;
    size_t value_start;
    lu_tagged_stream_range range;
} test_package;

/** Emits one LE word independently of library codecs. */
static size_t put_word(uint8_t* out, size_t pos, uint32_t word) {
    for (uint32_t i = 0; i < 4U; ++i)
        out[pos++] = (uint8_t)(word >> (8U * i));
    return pos;
}

/** Emits one test FName (name index and zero suffix). */
static size_t put_name(uint8_t* out, size_t pos, uint32_t name) {
    return put_word(out, put_word(out, pos, name), 0U);
}

/** Wraps independently authored modern tag/value bytes in a package using only the public ABI. */
static test_package make_package(const test_schema_node* schema, size_t count, const uint8_t* value,
                                 size_t size, uint8_t tag_flags) {
    static const char* const names[] = {"None",
                                        "/Script/CoreUObject",
                                        "Package",
                                        "Class",
                                        "Object",
                                        "Asset",
                                        "Data",
                                        "ArrayProperty",
                                        "SetProperty",
                                        "MapProperty",
                                        "OptionalProperty",
                                        "IntProperty",
                                        "FloatProperty",
                                        "UnknownProperty",
                                        "BoolProperty",
                                        "NameProperty",
                                        "StrProperty"};
    test_package result = {0};
    const size_t extension_size = tag_flags == 0x04U ? 6U : 0U;
    const size_t total = PREFIX + TAG_FIXED_WIDTH + TYPE_NODE_WIDTH * count + extension_size +
                         size + NONE_WIDTH + 1U;
    result.export_data = malloc(total);
    result.export_size = total;
    result.package = lu_package_create(NULL);
    CHECK(result.export_data && result.package);
    if (!result.export_data || !result.package)
        return result;
    uint8_t* p = result.export_data;
    p[0] = 0xB1U;
    size_t pos = put_name(p, PREFIX, PROPERTY);
    for (size_t i = 0; i < count; ++i) {
        pos = put_name(p, pos, schema[i].name);
        pos = put_word(p, pos, schema[i].child_count);
    }
    pos = put_word(p, pos, (uint32_t)size);
    p[pos++] = tag_flags;
    if (extension_size != 0U) {
        p[pos++] = 0x02U;           // Overridable information extension.
        p[pos++] = 0U;              // No overridden operation.
        pos = put_word(p, pos, 1U); // Experimental override form: do not decode as standard.
    }
    result.value_start = pos;
    if (size != 0U)
        memcpy(p + pos, value, size);
    pos = put_name(p, pos + size, NONE);
    result.range.offset = PREFIX;
    result.range.length = pos - PREFIX;
    result.range.export_index = EXP;
    p[pos++] = 0xE5U;
    CHECK(pos == total);

    uint32_t index = 0U;
    for (uint32_t i = CORE; i <= STR; ++i) {
        CHECK(lu_package_add_name(result.package, names[i], &index, NULL) == LU_OK);
        CHECK(index == i);
    }
    lu_import_info import = {0};
    import.class_package.index = CORE;
    import.class_name.index = PACKAGE;
    import.object_name.index = CORE;
    CHECK(lu_package_add_import(result.package, &import, &index, NULL) == LU_OK);
    import.class_name.index = CLASS;
    import.outer_index = -1;
    import.object_name.index = OBJECT;
    CHECK(lu_package_add_import(result.package, &import, &index, NULL) == LU_OK);

    lu_export_info export_info = {0};
    export_info.class_index = -2;
    export_info.object_name.index = ASSET;
    export_info.first_export_dependency = -1;
    CHECK(lu_package_add_export(result.package, &export_info, p, total, &index, NULL) == LU_OK);
    CHECK(index == EXP);
    return result;
}

/** Releases the library-owned handle and the fixture caller's buffer. */
static void release_package(test_package* test) {
    lu_package_release(test->package);
    free(test->export_data);
}

/** Looks up one node and checks structural kind/role. */
static lu_container_node_info node(const lu_numeric_container* tree, uint32_t index,
                                   lu_container_node_kind kind, lu_container_node_role role) {
    lu_container_node_info out = {0};
    CHECK(lu_numeric_container_get(tree, index, &out, NULL) == LU_OK);
    CHECK(out.kind == (uint32_t)kind && out.role == (uint32_t)role);
    return out;
}

/** Verifies a failed edit/read has not changed one byte of the export. */
static void unchanged(const test_package* test) {
    const uint8_t* output = NULL;
    size_t size = 0U;
    CHECK(lu_package_get_export_payload(test->package, EXP, &output, &size, NULL) == LU_OK);
    CHECK(output && size == test->export_size && memcmp(output, test->export_data, size) == 0);
}

/** Writes full package bytes with self-verification enabled. */
static uint8_t* write_package(lu_package* package, size_t* size) {
    uint8_t* output = NULL;
    lu_write_options options = {0};
    lu_write_options_init(&options);
    options.verify_saved_hash = 1U;
    options.verify_after_write = 1U;
    lu_error error = {0};
    const lu_status status = lu_package_write_memory(package, &options, &output, size, &error);
    if (status != LU_OK)
        fprintf(stderr, "write: %s\n", error.message);
    CHECK(status == LU_OK);
    return output;
}

/** Exercises ordered removals, unset/present-empty and real nested leaf edits through reopen. */
static void nested_map_update(void) {
    const test_schema_node schema[] = {{MAP, 2}, {INT, 0}, {OPTIONAL, 1}, {ARRAY, 1}, {FLOAT, 0}};
    const uint32_t words[] = {1U, 99U, 3U, 7U, 0U,          8U,         1U,
                              0U, 9U,  1U, 2U, 0x40600000U, 0x80000000U};
    uint8_t value[sizeof words];
    for (size_t i = 0; i < sizeof words / sizeof words[0]; ++i) {
        put_word(value, i * sizeof words[0], words[i]);
    }
    test_package test =
        make_package(schema, sizeof schema / sizeof schema[0], value, sizeof value, 0U);
    size_t before_size = 0U;
    uint8_t* before = write_package(test.package, &before_size);
    lu_open_options open = {0};
    lu_open_options_init(&open);
    open.verify_saved_hash = 1U;
    lu_package* reopened = lu_package_open_memory(before, before_size, &open, NULL);
    CHECK(reopened != NULL);
    lu_numeric_container* tree = NULL;
    CHECK(lu_package_read_numeric_container(reopened, &test.range, 0U, &tree, NULL) == LU_OK);
    CHECK(lu_numeric_container_count(tree) == 15U);
    const lu_container_node_info root = node(tree, 0U, LU_CONTAINER_MAP, LU_CONTAINER_ROOT);
    CHECK(root.flags == 0U && root.child_count == 4U && root.first_child == 1U &&
          root.parent_index == LU_CONTAINER_NO_INDEX && root.value_size == sizeof value);
    const lu_container_node_info removal =
        node(tree, 1U, LU_CONTAINER_NUMERIC, LU_CONTAINER_MAP_REMOVAL);
    CHECK(removal.numeric.value.i32 == 99 && removal.flags == 0U && removal.next_sibling == 2U);
    const lu_container_node_info pair =
        node(tree, 2U, LU_CONTAINER_MAP_PAIR, LU_CONTAINER_MAP_ENTRY);
    CHECK(pair.first_child == 3U && pair.next_sibling == 5U && pair.child_count == 2U);
    const lu_container_node_info unset =
        node(tree, 4U, LU_CONTAINER_OPTIONAL, LU_CONTAINER_MAP_VALUE);
    CHECK(unset.flags == 0U && unset.child_count == 0U && unset.value_size == 4U);
    const lu_container_node_info empty =
        node(tree, 7U, LU_CONTAINER_OPTIONAL, LU_CONTAINER_MAP_VALUE);
    CHECK(empty.flags == LU_CONTAINER_OPTIONAL_PRESENT && empty.first_child == 8U &&
          empty.value_size == 8U);
    CHECK(node(tree, 8U, LU_CONTAINER_ARRAY, LU_CONTAINER_OPTIONAL_VALUE).child_count == 0U);
    const lu_container_node_info leaf =
        node(tree, 13U, LU_CONTAINER_NUMERIC, LU_CONTAINER_ARRAY_ELEMENT);
    CHECK(leaf.flags == LU_CONTAINER_NUMERIC_EDITABLE && leaf.numeric.kind == LU_NUMERIC_FLOAT &&
          leaf.numeric.value.f32 == 3.5F && leaf.next_sibling == 14U);

    lu_numeric_value replacement = {0};
    replacement.kind = LU_NUMERIC_INT32;
    replacement.value.i32 = 42;
    CHECK(lu_package_set_numeric_container_leaf(reopened, &test.range, 0U, 1U, &replacement,
                                                NULL) == LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(lu_package_set_numeric_container_leaf(reopened, &test.range, 0U, 3U, &replacement,
                                                NULL) == LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(lu_package_set_numeric_container_leaf(reopened, &test.range, 0U, 13U, &replacement,
                                                NULL) == LU_ERROR_INVALID_ARGUMENT);
    size_t refused_size = 0U;
    uint8_t* refused = write_package(reopened, &refused_size);
    CHECK(refused && before && refused_size == before_size &&
          memcmp(refused, before, before_size) == 0);
    lu_buffer_release(refused);

    replacement.kind = LU_NUMERIC_FLOAT;
    replacement.value.f32 = 2.0F;
    CHECK(lu_package_set_numeric_container_leaf(reopened, &test.range, 0U, 13U, &replacement,
                                                NULL) == LU_OK);
    size_t after_size = 0U;
    uint8_t* after = write_package(reopened, &after_size);
    lu_package_release(reopened);
    CHECK(node(tree, 13U, LU_CONTAINER_NUMERIC, LU_CONTAINER_ARRAY_ELEMENT).numeric.value.f32 ==
          3.5F);
    lu_numeric_container_release(tree);
    tree = NULL;

    lu_package* edited = lu_package_open_memory(after, after_size, &open, NULL);
    CHECK(edited);
    CHECK(lu_package_read_numeric_container(edited, &test.range, 0U, &tree, NULL) == LU_OK);
    CHECK(node(tree, 13U, LU_CONTAINER_NUMERIC, LU_CONTAINER_ARRAY_ELEMENT).numeric.value.f32 ==
          2.0F);
    lu_numeric_container_release(tree);
    lu_export_info entry = {0};
    CHECK(lu_package_get_export(edited, EXP, &entry, NULL) == LU_OK);
    CHECK(after_size == before_size && entry.serial_offset >= 0);
    const size_t leaf_at =
        (size_t)entry.serial_offset + test.value_start + (size_t)leaf.value_offset;
    CHECK(leaf_at <= after_size && leaf.value_size <= after_size - leaf_at);
    if (after && before && after_size == before_size && leaf_at <= after_size &&
        leaf.value_size == 4U && leaf.value_size <= after_size - leaf_at &&
        after_size >= SAVED_HASH_START + SAVED_HASH_WIDTH) {
        const uint8_t expected[] = {0x00U, 0x00U, 0x00U, 0x40U};
        CHECK(memcmp(after + leaf_at, expected, sizeof expected) == 0);
        CHECK(memcmp(after + SAVED_HASH_START, before + SAVED_HASH_START, SAVED_HASH_WIDTH) != 0);
        for (size_t i = 0; i < after_size; ++i) {
            if ((i < SAVED_HASH_START || i >= SAVED_HASH_START + SAVED_HASH_WIDTH) &&
                (i < leaf_at || i >= leaf_at + sizeof expected)) {
                CHECK(after[i] == before[i]);
            }
        }
    }
    lu_package_release(edited);
    lu_buffer_release(before);
    lu_buffer_release(after);
    release_package(&test);
}

/** Covers set deltas and the map replacement sentinel without spurious items. */
static void set_and_replace_map(void) {
    const test_schema_node sets[] = {{ARRAY, 1}, {SET, 1}, {INT, 0}};
    const uint8_t records[] = {1, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0,
                               2, 0, 0, 0, 4, 0, 0, 0, 9, 0, 0, 0};
    test_package set =
        make_package(sets, sizeof sets / sizeof sets[0], records, sizeof records, 0U);
    lu_numeric_container* tree = NULL;
    CHECK(lu_package_read_numeric_container(set.package, &set.range, 0U, &tree, NULL) == LU_OK);
    CHECK(lu_numeric_container_count(tree) == 5U);
    CHECK(node(tree, 2U, LU_CONTAINER_NUMERIC, LU_CONTAINER_SET_REMOVAL).numeric.value.i32 == 2);
    CHECK(node(tree, 3U, LU_CONTAINER_NUMERIC, LU_CONTAINER_SET_ELEMENT).numeric.value.i32 == 4);
    CHECK(node(tree, 4U, LU_CONTAINER_NUMERIC, LU_CONTAINER_SET_ELEMENT).numeric.value.i32 == 9);
    lu_numeric_value replacement = {0};
    replacement.kind = LU_NUMERIC_INT32;
    replacement.value.i32 = 77;
    CHECK(lu_package_set_numeric_container_leaf(set.package, &set.range, 0U, 3U, &replacement,
                                                NULL) == LU_ERROR_UNSUPPORTED_OPERATION);
    unchanged(&set);
    lu_numeric_container_release(tree);
    release_package(&set);

    const test_schema_node map[] = {{MAP, 2}, {INT, 0}, {INT, 0}};
    const uint8_t replace_none[] = {0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0};
    test_package replace =
        make_package(map, sizeof map / sizeof map[0], replace_none, sizeof replace_none, 0U);
    tree = NULL;
    CHECK(lu_package_read_numeric_container(replace.package, &replace.range, 0U, &tree, NULL) ==
          LU_OK);
    CHECK(lu_numeric_container_count(tree) == 1U);
    const lu_container_node_info empty = node(tree, 0U, LU_CONTAINER_MAP, LU_CONTAINER_ROOT);
    CHECK(empty.flags == LU_CONTAINER_MAP_REPLACES_DEFAULTS && empty.child_count == 0U &&
          empty.first_child == LU_CONTAINER_NO_INDEX);
    lu_numeric_container_release(tree);
    release_package(&replace);
}

/** Asserts both read and edit reject a malformed or unsupported field without touching bytes. */
static void reject_field(const test_schema_node* schema, size_t count, const uint8_t* value,
                         size_t size, uint8_t flags, lu_status expected) {
    test_package test = make_package(schema, count, value, size, flags);
    lu_error error = {0};
    lu_numeric_container* tree = NULL;
    CHECK(lu_package_read_numeric_container(test.package, &test.range, 0U, &tree, &error) ==
          expected);
    CHECK(tree == NULL && error.code == expected);
    lu_numeric_container_release(tree);

    lu_numeric_value replacement = {0};
    replacement.kind = LU_NUMERIC_INT32;
    CHECK(lu_package_set_numeric_container_leaf(test.package, &test.range, 0U, 0U, &replacement,
                                                &error) == expected);
    unchanged(&test);
    release_package(&test);
}

/** Covers malformed counts/presence, unsupported schemas/flags and both parser budgets. */
static void reject_values(void) {
    const test_schema_node array[] = {{ARRAY, 1}, {INT, 0}};
    const test_schema_node invalid_arity[] = {{MAP, 1}, {INT, 0}};
    const test_schema_node invalid_leaf[] = {{ARRAY, 1}, {BLOB, 0}};
    const test_schema_node map[] = {{MAP, 2}, {INT, 0}, {INT, 0}};
    const test_schema_node opt[] = {{OPTIONAL, 1}, {INT, 0}};
    const uint8_t empty[] = {0U, 0U, 0U, 0U};
    const uint8_t trailing[] = {0U, 0U, 0U, 0U, 0x33U};
    const uint8_t short_value[] = {1U, 0U, 0U, 0U};
    const uint8_t non_boolean[] = {2U, 0U, 0U, 0U};
    const uint8_t negative_map[] = {0xfe, 0xff, 0xff, 0xff, 0U, 0U, 0U, 0U};
    reject_field(array, 2U, trailing, sizeof trailing, 0U, LU_ERROR_MALFORMED_PROPERTY);
    reject_field(array, 2U, short_value, sizeof short_value, 0U, LU_ERROR_MALFORMED_PROPERTY);
    reject_field(invalid_arity, 2U, empty, sizeof empty, 0U, LU_ERROR_MALFORMED_PROPERTY);
    reject_field(invalid_leaf, 2U, empty, sizeof empty, 0U, LU_ERROR_UNSUPPORTED_OPERATION);
    reject_field(array, 2U, empty, sizeof empty, 0x04U, LU_ERROR_UNSUPPORTED_OPERATION);
    reject_field(array, 2U, empty, sizeof empty, 0x08U, LU_ERROR_UNSUPPORTED_OPERATION);
    reject_field(array, 2U, empty, sizeof empty, 0x40U, LU_ERROR_UNSUPPORTED_OPERATION);
    reject_field(map, 3U, negative_map, sizeof negative_map, 0U, LU_ERROR_MALFORMED_PROPERTY);
    reject_field(opt, 2U, non_boolean, sizeof non_boolean, 0U, LU_ERROR_MALFORMED_PROPERTY);

    test_schema_node deep[34];
    for (size_t i = 0; i < 33U; ++i)
        deep[i] = (test_schema_node){ARRAY, 1U};
    deep[33] = (test_schema_node){INT, 0U};
    reject_field(deep, 34U, empty, sizeof empty, 0U, LU_ERROR_UNSUPPORTED_OPERATION);

    const uint32_t count = UINT32_C(1) << 16U;
    const size_t count_bytes = (size_t)(count + 1U) * sizeof(uint32_t);
    uint8_t* many = calloc(count_bytes, 1U);
    CHECK(many);
    if (many != NULL) {
        put_word(many, 0U, count);
        reject_field(array, 2U, many, count_bytes, 0U, LU_ERROR_UNSUPPORTED_OPERATION);
        free(many);
    }
}

/** Looks up one fixed node with its actual contained leaf kind and wire width. */
static lu_fixed_container_node_info fixed_node(const lu_fixed_container* tree, uint32_t index,
                                               lu_fixed_container_node_kind kind, uint64_t width) {
    lu_fixed_container_node_info info = {0};
    CHECK(lu_fixed_container_get(tree, index, &info, NULL) == LU_OK);
    CHECK(info.kind == (uint32_t)kind && info.value_size == width);
    return info;
}

/** Saves/reopens a real package and proves only the targeted fixed leaf and hash bytes changed. */
static void verify_fixed_edit(const test_package* test, uint32_t leaf_index,
                              lu_fixed_container_leaf value, const uint8_t* expected,
                              size_t expected_size) {
    size_t before_size = 0U;
    uint8_t* before = write_package(test->package, &before_size);
    lu_open_options options = {0};
    lu_open_options_init(&options);
    options.verify_saved_hash = 1U;
    lu_package* reopened = lu_package_open_memory(before, before_size, &options, NULL);
    CHECK(reopened);

    lu_fixed_container* tree = NULL;
    CHECK(lu_package_read_fixed_container(reopened, &test->range, 0U, &tree, NULL) == LU_OK);
    const lu_fixed_container_node_info old_leaf =
        fixed_node(tree, leaf_index, (lu_fixed_container_node_kind)value.kind, expected_size);
    CHECK((old_leaf.flags & LU_FIXED_CONTAINER_LEAF_EDITABLE) != 0U);
    lu_fixed_container_release(tree);
    CHECK(lu_package_set_fixed_container_leaf(reopened, &test->range, 0U, leaf_index, &value,
                                              NULL) == LU_OK);
    size_t after_size = 0U;
    uint8_t* after = write_package(reopened, &after_size);
    lu_package_release(reopened);

    lu_package* edited = lu_package_open_memory(after, after_size, &options, NULL);
    CHECK(edited);
    tree = NULL;
    CHECK(lu_package_read_fixed_container(edited, &test->range, 0U, &tree, NULL) == LU_OK);
    const lu_fixed_container_node_info new_leaf =
        fixed_node(tree, leaf_index, (lu_fixed_container_node_kind)value.kind, expected_size);
    CHECK(new_leaf.value_offset == old_leaf.value_offset && new_leaf.leaf.kind == value.kind);
    if (value.kind == LU_FIXED_CONTAINER_BOOL) {
        CHECK(new_leaf.leaf.value.boolean == value.value.boolean);
    } else if (value.kind == LU_FIXED_CONTAINER_NAME) {
        CHECK(new_leaf.leaf.value.name.index == value.value.name.index &&
              new_leaf.leaf.value.name.number == value.value.name.number);
    }
    lu_export_info export_info = {0};
    CHECK(lu_package_get_export(edited, EXP, &export_info, NULL) == LU_OK);
    CHECK(export_info.serial_offset >= 0 && after_size == before_size);
    const size_t leaf_at =
        (size_t)export_info.serial_offset + test->value_start + (size_t)new_leaf.value_offset;
    CHECK(leaf_at <= after_size && expected_size <= after_size - leaf_at);
    if (before != NULL && after != NULL && before_size == after_size &&
        after_size >= SAVED_HASH_START + SAVED_HASH_WIDTH && leaf_at <= after_size &&
        expected_size <= after_size - leaf_at) {
        CHECK(memcmp(after + leaf_at, expected, expected_size) == 0);
        CHECK(memcmp(after + SAVED_HASH_START, before + SAVED_HASH_START, SAVED_HASH_WIDTH) != 0);
        for (size_t i = 0; i < after_size; ++i) {
            if ((i < SAVED_HASH_START || i >= SAVED_HASH_START + SAVED_HASH_WIDTH) &&
                (i < leaf_at || i >= leaf_at + expected_size)) {
                CHECK(after[i] == before[i]);
            }
        }
    }
    lu_fixed_container_release(tree);
    lu_package_release(edited);
    lu_buffer_release(before);
    lu_buffer_release(after);
}

/** One-byte direct bools sit after separate four-byte optional presence words without alignment. */
static void fixed_bool_containers(void) {
    const test_schema_node schema[] = {{ARRAY, 1U}, {OPTIONAL, 1U}, {BOOL, 0U}};
    const uint8_t input[] = {2, 0, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0};
    const size_t n = sizeof schema / sizeof schema[0];
    test_package test = make_package(schema, n, input, sizeof input, 0U);
    lu_fixed_container* tree = NULL;
    CHECK(lu_package_read_fixed_container(test.package, &test.range, 0U, &tree, NULL) == LU_OK);
    CHECK(lu_fixed_container_count(tree) == 5U);
    const lu_fixed_container_node_info first = fixed_node(tree, 2U, LU_FIXED_CONTAINER_BOOL, 1U);
    const lu_fixed_container_node_info next = fixed_node(tree, 4U, LU_FIXED_CONTAINER_BOOL, 1U);
    CHECK(first.value_offset == 8U && first.leaf.value.boolean == 1U);
    CHECK(next.value_offset == 13U && next.leaf.value.boolean == 0U);
    CHECK(fixed_node(tree, 1U, LU_FIXED_CONTAINER_OPTIONAL, 5U).flags ==
          LU_FIXED_CONTAINER_OPTIONAL_PRESENT);
    lu_numeric_container* numeric_only = NULL;
    CHECK(lu_package_read_numeric_container(test.package, &test.range, 0U, &numeric_only, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION &&
          numeric_only == NULL);
    lu_numeric_container_release(numeric_only);

    lu_fixed_container_leaf replacement = {0};
    replacement.kind = LU_FIXED_CONTAINER_BOOL;
    replacement.value.boolean = 2U;
    CHECK(lu_package_set_fixed_container_leaf(test.package, &test.range, 0U, 2U, &replacement,
                                              NULL) == LU_ERROR_INVALID_ARGUMENT);
    replacement.kind = LU_FIXED_CONTAINER_NUMERIC;
    replacement.value.numeric.kind = LU_NUMERIC_INT8;
    replacement.value.numeric.value.i8 = 0;
    CHECK(lu_package_set_fixed_container_leaf(test.package, &test.range, 0U, 2U, &replacement,
                                              NULL) == LU_ERROR_INVALID_ARGUMENT);
    unchanged(&test);
    lu_fixed_container_release(tree);

    const uint8_t expected[] = {0};
    replacement.kind = LU_FIXED_CONTAINER_BOOL;
    replacement.value.boolean = 0U;
    verify_fixed_edit(&test, 2U, replacement, expected, sizeof expected);
    release_package(&test);
}

/** Name leaves preserve both signed fields and cannot alter map identity records. */
static void fixed_name_containers(void) {
    const test_schema_node schema[] = {{MAP, 2U}, {NAME, 0U}, {OPTIONAL, 1U}, {NAME, 0U}};
    const uint32_t words[] = {1U, CLASS,  UINT32_MAX - 2U, 1U, ASSET, UINT32_MAX - 4U,
                              1U, OBJECT, UINT32_MAX - 16U};
    uint8_t input[sizeof words];
    for (size_t i = 0; i < sizeof words / sizeof words[0]; ++i) {
        put_word(input, i * sizeof words[0], words[i]);
    }
    test_package test =
        make_package(schema, sizeof schema / sizeof schema[0], input, sizeof input, 0U);
    lu_fixed_container* tree = NULL;
    CHECK(lu_package_read_fixed_container(test.package, &test.range, 0U, &tree, NULL) == LU_OK);
    CHECK(lu_fixed_container_count(tree) == 6U);
    const lu_fixed_container_node_info removal = fixed_node(tree, 1U, LU_FIXED_CONTAINER_NAME, 8U);
    const lu_fixed_container_node_info key = fixed_node(tree, 3U, LU_FIXED_CONTAINER_NAME, 8U);
    const lu_fixed_container_node_info leaf = fixed_node(tree, 5U, LU_FIXED_CONTAINER_NAME, 8U);
    CHECK(removal.role == LU_CONTAINER_MAP_REMOVAL && removal.flags == 0U &&
          removal.leaf.value.name.index == CLASS && removal.leaf.value.name.number == -3);
    CHECK(key.role == LU_CONTAINER_MAP_KEY && key.flags == 0U &&
          key.leaf.value.name.index == ASSET && key.leaf.value.name.number == -5);
    CHECK(leaf.role == LU_CONTAINER_OPTIONAL_VALUE && leaf.value_offset == 28U &&
          leaf.leaf.value.name.index == OBJECT && leaf.leaf.value.name.number == -17);
    lu_fixed_container_release(tree);

    lu_fixed_container_leaf replacement = {0};
    replacement.kind = LU_FIXED_CONTAINER_NAME;
    replacement.value.name.index = CORE;
    replacement.value.name.number = INT32_MIN + 1;
    CHECK(lu_package_set_fixed_container_leaf(test.package, &test.range, 0U, 1U, &replacement,
                                              NULL) == LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(lu_package_set_fixed_container_leaf(test.package, &test.range, 0U, 3U, &replacement,
                                              NULL) == LU_ERROR_UNSUPPORTED_OPERATION);
    replacement.value.name.index = INT32_MAX;
    CHECK(lu_package_set_fixed_container_leaf(test.package, &test.range, 0U, 5U, &replacement,
                                              NULL) == LU_ERROR_INVALID_ARGUMENT);
    unchanged(&test);
    replacement.value.name.index = CORE;
    const uint8_t expected[] = {CORE, 0U, 0U, 0U, 1U, 0U, 0U, 0x80U};
    verify_fixed_edit(&test, 5U, replacement, expected, sizeof expected);
    release_package(&test);
}

/** Fixed leaf failures must not produce a partial tree or change existing payload bytes. */
static void reject_fixed_leaf(uint32_t type, const uint8_t* bytes, size_t size, uint8_t flags,
                              lu_status expected) {
    const test_schema_node array[] = {{ARRAY, 1U}, {type, 0U}};
    test_package test = make_package(array, sizeof array / sizeof array[0], bytes, size, flags);
    lu_fixed_container* result = NULL;
    CHECK(lu_package_read_fixed_container(test.package, &test.range, 0U, &result, NULL) ==
          expected);
    CHECK(result == NULL);
    lu_fixed_container_release(result);
    const lu_fixed_container_leaf replacement = {.kind = LU_FIXED_CONTAINER_BOOL};
    CHECK(lu_package_set_fixed_container_leaf(test.package, &test.range, 0U, 1U, &replacement,
                                              NULL) == expected);
    unchanged(&test);
    release_package(&test);
}

/** Distinguishes bare Bool from the scalar tag bit and ordinary 4-byte archive boolean. */
static void reject_fixed_values(void) {
    const uint8_t non_boolean[] = {1, 0, 0, 0, 2};
    const uint8_t long_boolean[] = {1, 0, 0, 0, 1, 0, 0, 0};
    const uint8_t good_boolean[] = {1, 0, 0, 0, 1};
    const uint8_t unknown_name[] = {1, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0};
    const uint8_t truncated_name[] = {1, 0, 0, 0, ASSET, 0, 0, 0};
    reject_fixed_leaf(BOOL, non_boolean, sizeof non_boolean, 0U, LU_ERROR_MALFORMED_PROPERTY);
    reject_fixed_leaf(BOOL, long_boolean, sizeof long_boolean, 0U, LU_ERROR_MALFORMED_PROPERTY);
    reject_fixed_leaf(BOOL, good_boolean, sizeof good_boolean, 0x10U,
                      LU_ERROR_UNSUPPORTED_OPERATION);
    reject_fixed_leaf(NAME, unknown_name, sizeof unknown_name, 0U, LU_ERROR_MALFORMED_PROPERTY);
    reject_fixed_leaf(NAME, truncated_name, sizeof truncated_name, 0U, LU_ERROR_MALFORMED_PROPERTY);
}

/** Copies a caller-owned lossless raw string using the standalone scalar API. */
static lu_fstring_value* string_value(uint32_t form, size_t units, const uint8_t* ansi,
                                      const uint16_t* utf16) {
    const lu_fstring_view view = {form, units, ansi, utf16};
    lu_fstring_value* value = NULL;
    CHECK(lu_fstring_create(&view, &value, NULL) == LU_OK && value != NULL);
    return value;
}

/** Checks String metadata via the new public API without using the library to build fixtures. */
static lu_string_container_node_info string_node(const lu_string_container* tree, uint32_t index,
                                                 uint32_t form, uint64_t units, uint64_t width) {
    lu_string_container_node_info info = {0};
    CHECK(lu_string_container_get(tree, index, &info, NULL) == LU_OK);
    CHECK(info.layout.kind == LU_STRING_CONTAINER_FSTRING && info.layout.value_size == width &&
          info.string_form == form && info.string_units == units);
    return info;
}

/** Owns mixed wire forms, rejects conversions, and preserves all other bytes across saving. */
static void string_container_roundtrip(void) {
    const test_schema_node schema[] = {{ARRAY, 1U}, {OPTIONAL, 1U}, {STR, 0U}};
    const uint8_t value[] = {
        5, 0, 0, 0, 1,    0,    0,    0,    3,    0,    0,    0,    0xE9, 0x51,
        0,                                                                   /* ANSI, not UTF-8. */
        1, 0, 0, 0, 0xFD, 0xFF, 0xFF, 0xFF, 0x3D, 0xD8, 0x80, 0xDE, 0,    0, /* U+1F680. */
        1, 0, 0, 0, 1,    0,    0,    0,    0,      /* Legacy ANSI empty. */
        1, 0, 0, 0, 0,    0,    0,    0,            /* Canonical empty. */
        1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0,    0 /* Legacy UTF-16 empty. */
    };
    test_package test =
        make_package(schema, sizeof schema / sizeof schema[0], value, sizeof value, 0U);
    size_t before_size = 0U;
    uint8_t* before = write_package(test.package, &before_size);
    lu_open_options options = {0};
    lu_open_options_init(&options);
    options.verify_saved_hash = 1U;
    lu_package* reopened = lu_package_open_memory(before, before_size, &options, NULL);
    CHECK(reopened);

    lu_string_container* tree = NULL;
    CHECK(lu_package_read_string_container(reopened, &test.range, 0U, &tree, NULL) == LU_OK);
    CHECK(lu_string_container_count(tree) == 11U);
    const lu_string_container_node_info ansi = string_node(tree, 2U, LU_FSTRING_ANSI, 2U, 7U);
    const lu_string_container_node_info wide = string_node(tree, 4U, LU_FSTRING_UTF16, 2U, 10U);
    CHECK(ansi.layout.value_offset == 8U && wide.layout.value_offset == 19U);
    string_node(tree, 6U, LU_FSTRING_ANSI, 0U, 5U);
    string_node(tree, 8U, LU_FSTRING_EMPTY, 0U, 4U);
    string_node(tree, 10U, LU_FSTRING_UTF16, 0U, 6U);
    lu_container_fstring_wire_view snapshot = {0};
    CHECK(lu_string_container_get_fstring_wire(tree, 2U, &snapshot, NULL) == LU_OK);
    CHECK(snapshot.size == 7U && snapshot.swapped == 0U && snapshot.data &&
          memcmp(snapshot.data, value + 8U, snapshot.size) == 0);
    const lu_container_fstring_wire_view sentinel = snapshot;
    CHECK(lu_string_container_get_fstring_wire(tree, 0U, &snapshot, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(snapshot.data == sentinel.data && snapshot.size == sentinel.size);

    lu_fixed_container* fixed = NULL;
    CHECK(lu_package_read_fixed_container(reopened, &test.range, 0U, &fixed, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION &&
          fixed == NULL);
    lu_fixed_container_release(fixed);
    const uint8_t short_ansi[] = {0xF1U};
    const uint8_t same_width_wrong_form[] = {0x41U, 0x42U, 0x43U, 0x44U, 0x45U};
    lu_fstring_value* shorter = string_value(LU_FSTRING_ANSI, 1U, short_ansi, NULL);
    lu_fstring_value* convert =
        string_value(LU_FSTRING_ANSI, sizeof same_width_wrong_form, same_width_wrong_form, NULL);
    lu_fstring_value* canonical = string_value(LU_FSTRING_EMPTY, 0U, NULL, NULL);
    CHECK(lu_package_set_string_container_fstring(reopened, &test.range, 0U, 2U, shorter, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(lu_package_set_string_container_fstring(reopened, &test.range, 0U, 4U, convert, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(lu_package_set_string_container_fstring(reopened, &test.range, 0U, 6U, canonical, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    lu_fstring_release(shorter);
    lu_fstring_release(convert);
    lu_fstring_release(canonical);
    size_t refused_size = 0U;
    uint8_t* refused = write_package(reopened, &refused_size);
    CHECK(before && refused && before_size == refused_size &&
          memcmp(before, refused, before_size) == 0);
    lu_buffer_release(refused);

    const uint8_t ansi_update[] = {0xA3U, 0x49U};
    const uint16_t utf16_update[] = {0xD83DU, 0xDE00U}; /* U+1F600. */
    lu_fstring_value* ansi_value = string_value(LU_FSTRING_ANSI, 2U, ansi_update, NULL);
    lu_fstring_value* wide_value = string_value(LU_FSTRING_UTF16, 2U, NULL, utf16_update);
    CHECK(lu_package_set_string_container_fstring(reopened, &test.range, 0U, 2U, ansi_value,
                                                  NULL) == LU_OK);
    CHECK(lu_package_set_string_container_fstring(reopened, &test.range, 0U, 4U, wide_value,
                                                  NULL) == LU_OK);
    lu_fstring_release(ansi_value);
    lu_fstring_release(wide_value);
    size_t after_size = 0U;
    uint8_t* after = write_package(reopened, &after_size);
    lu_package_release(reopened);

    lu_fstring_value* retained = NULL;
    CHECK(lu_fstring_decode(snapshot.swapped, snapshot.data, snapshot.size, &retained, NULL) ==
          LU_OK);
    lu_fstring_view previous = {0};
    CHECK(lu_fstring_get_view(retained, &previous, NULL) == LU_OK && previous.ansi &&
          previous.units == 2U && previous.ansi[0] == 0xE9U);
    lu_fstring_release(retained);
    lu_string_container_release(tree);
    tree = NULL;

    lu_package* edited = lu_package_open_memory(after, after_size, &options, NULL);
    CHECK(edited);
    CHECK(lu_package_read_string_container(edited, &test.range, 0U, &tree, NULL) == LU_OK);
    const uint8_t expected_a[] = {3, 0, 0, 0, 0xA3, 0x49, 0};
    const uint8_t expected_w[] = {0xFD, 0xFF, 0xFF, 0xFF, 0x3D, 0xD8, 0, 0xDE, 0, 0};
    lu_container_fstring_wire_view a = {0}, w = {0};
    CHECK(lu_string_container_get_fstring_wire(tree, 2U, &a, NULL) == LU_OK &&
          a.size == sizeof expected_a && a.data && memcmp(a.data, expected_a, a.size) == 0);
    CHECK(lu_string_container_get_fstring_wire(tree, 4U, &w, NULL) == LU_OK &&
          w.size == sizeof expected_w && w.data && memcmp(w.data, expected_w, w.size) == 0);
    lu_export_info entry = {0};
    CHECK(lu_package_get_export(edited, EXP, &entry, NULL) == LU_OK && entry.serial_offset >= 0);
    const size_t start = (size_t)entry.serial_offset + test.value_start;
    const size_t ansi_at = start + (size_t)ansi.layout.value_offset;
    const size_t wide_at = start + (size_t)wide.layout.value_offset;
    CHECK(before && after && after_size == before_size && wide_at <= after_size &&
          sizeof expected_w <= after_size - wide_at);
    if (before && after && after_size == before_size &&
        after_size >= SAVED_HASH_START + SAVED_HASH_WIDTH && wide_at <= after_size &&
        sizeof expected_w <= after_size - wide_at) {
        CHECK(memcmp(after + SAVED_HASH_START, before + SAVED_HASH_START, SAVED_HASH_WIDTH) != 0);
        for (size_t i = 0; i < after_size; ++i) {
            if ((i < SAVED_HASH_START || i >= SAVED_HASH_START + SAVED_HASH_WIDTH) &&
                (i < ansi_at || i >= ansi_at + sizeof expected_a) &&
                (i < wide_at || i >= wide_at + sizeof expected_w))
                CHECK(after[i] == before[i]);
        }
    }
    lu_string_container_release(tree);
    lu_package_release(edited);
    lu_buffer_release(before);
    lu_buffer_release(after);
    release_package(&test);
}

/** A fixed leaf in a mixed tree stays editable, but a string key is always identity. */
static void string_key_and_fixed_value(void) {
    const test_schema_node schema[] = {{MAP, 2U}, {STR, 0U}, {BOOL, 0U}};
    const uint8_t wire[] = {0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 0x4B, 0, 1};
    test_package test = make_package(schema, 3U, wire, sizeof wire, 0U);
    lu_string_container* tree = NULL;
    CHECK(lu_package_read_string_container(test.package, &test.range, 0U, &tree, NULL) == LU_OK);
    const lu_string_container_node_info key = string_node(tree, 2U, LU_FSTRING_ANSI, 1U, 6U);
    CHECK(key.layout.flags == 0U && key.layout.role == LU_CONTAINER_MAP_KEY);
    const uint8_t change[] = {0x5AU};
    lu_fstring_value* text = string_value(LU_FSTRING_ANSI, 1U, change, NULL);
    CHECK(lu_package_set_string_container_fstring(test.package, &test.range, 0U, 2U, text, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    lu_fstring_release(text);
    unchanged(&test);
    lu_fixed_container_leaf flag = {0};
    flag.kind = LU_FIXED_CONTAINER_BOOL;
    CHECK(lu_package_set_string_container_fixed_leaf(test.package, &test.range, 0U, 3U, &flag,
                                                     NULL) == LU_OK);
    test.export_data[test.value_start + sizeof wire - 1U] = 0U;
    unchanged(&test);
    lu_string_container_release(tree);
    release_package(&test);
}

/** Rejects malformed or independently budget-exhausted FString sequences without mutation. */
static void reject_string_array(const uint8_t* wire, size_t size, lu_status expected) {
    const test_schema_node schema[] = {{ARRAY, 1U}, {STR, 0U}};
    test_package test = make_package(schema, 2U, wire, size, 0U);
    lu_string_container* tree = NULL;
    CHECK(lu_package_read_string_container(test.package, &test.range, 0U, &tree, NULL) == expected);
    CHECK(tree == NULL);
    lu_string_container_release(tree);
    lu_fstring_value* replacement = string_value(LU_FSTRING_EMPTY, 0U, NULL, NULL);
    CHECK(lu_package_set_string_container_fstring(test.package, &test.range, 0U, 1U, replacement,
                                                  NULL) == expected);
    lu_fstring_release(replacement);
    unchanged(&test);
    release_package(&test);
}

static void string_budgets_and_corruption(void) {
    const uint8_t no_nul[] = {1, 0, 0, 0, 2, 0, 0, 0, 0x44, 0x45};
    reject_string_array(no_nul, sizeof no_nul, LU_ERROR_MALFORMED_PROPERTY);
    const uint32_t many_count = 8193U;
    const size_t many_size = sizeof(uint32_t) * (many_count + 1U);
    uint8_t* many = calloc(many_size, 1U);
    CHECK(many);
    if (many != NULL) {
        put_word(many, 0U, many_count);
        reject_string_array(many, many_size, LU_ERROR_UNSUPPORTED_OPERATION);
        free(many);
    }
    const uint32_t chars = 900000U, count = 5U;
    const size_t item = sizeof(uint32_t) + chars + 1U, size = sizeof(uint32_t) + count * item;
    uint8_t* large = malloc(size);
    CHECK(large);
    if (large != NULL) {
        size_t pos = put_word(large, 0U, count);
        for (uint32_t i = 0U; i < count; ++i) {
            pos = put_word(large, pos, chars + 1U);
            memset(large + pos, 0xD0, chars);
            pos += chars;
            large[pos++] = 0U;
        }
        reject_string_array(large, size, LU_ERROR_UNSUPPORTED_OPERATION);
        free(large);
    }
}

int main(void) {
    nested_map_update();
    set_and_replace_map();
    reject_values();
    fixed_bool_containers();
    fixed_name_containers();
    reject_fixed_values();
    string_container_roundtrip();
    string_key_and_fixed_value();
    string_budgets_and_corruption();
    return GFailures != 0 ? 1 : 0;
}
