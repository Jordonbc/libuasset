// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/api/c_abi_acceptance_fixture.h"

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static unsigned GFailures;

static uasset_package* open_bytes(const uint8_t* bytes, size_t size) {
    uasset_open_options options = {0};
    uasset_error error = {0};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_package* package = uasset_package_open_memory(bytes, size, &options, &error);
    if (package == NULL) {
        fprintf(stderr, "fixture open failed: %s\n", error.message);
    }
    return package;
}

static int string_equals(const uasset_string* value, const char* expected) {
    const size_t expected_length = strlen(expected);
    return value->data != NULL && value->length == expected_length &&
           (expected_length == 0U || memcmp(value->data, expected, expected_length) == 0);
}

static void release_metadata(uasset_object_metadata* metadata) {
    if (metadata->name.data != NULL) {
        uasset_string_release(&metadata->name);
    }
    if (metadata->path.data != NULL) {
        uasset_string_release(&metadata->path);
    }
    if (metadata->class_path.data != NULL) {
        uasset_string_release(&metadata->class_path);
    }
}

static void check_package_metadata(uasset_package* package) {
    uasset_package_metadata metadata = {0};
    uasset_error error = {0};
    CHECK(uasset_package_get_metadata(package, &metadata, &error) == UASSET_OK);
    CHECK(metadata.struct_size == sizeof(metadata));
    CHECK(metadata.name_count == 21U);
    CHECK(metadata.import_count == 2U);
    CHECK(metadata.export_count == 3U);
    CHECK(string_equals(&metadata.package_name, "/Game/Test"));
    if (metadata.package_name.data != NULL) {
        uasset_string_release(&metadata.package_name);
    }
}

static void check_object_metadata(uasset_package* package) {
    uasset_error error = {0};
    uasset_object_metadata metadata = {0};
    CHECK(uasset_package_get_object_metadata(package, UASSET_OBJECT_EXPORT, 2U, &metadata,
                                             &error) == UASSET_OK);
    CHECK(metadata.kind == UASSET_OBJECT_EXPORT && metadata.index == 2U);
    CHECK(string_equals(&metadata.name, "Asset"));
    CHECK(string_equals(&metadata.path, "/Game/Test.Asset"));
    CHECK(string_equals(&metadata.class_path, "/Script/CoreUObject.Object"));
    release_metadata(&metadata);

    memset(&metadata, 0, sizeof(metadata));
    CHECK(uasset_package_get_object_metadata(package, UASSET_OBJECT_IMPORT, 1U, &metadata,
                                             &error) == UASSET_OK);
    CHECK(metadata.kind == UASSET_OBJECT_IMPORT && metadata.index == 1U);
    CHECK(string_equals(&metadata.name, "Object"));
    CHECK(string_equals(&metadata.path, "/Script/CoreUObject.Object"));
    CHECK(string_equals(&metadata.class_path, "/Script/CoreUObject.Class"));
    release_metadata(&metadata);
}

static void check_lookup(uasset_package* package) {
    uasset_error error = {0};
    uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
    uint32_t index = 0xDEADBEEFU;
    uint32_t matches = 0U;
    CHECK(uasset_package_find_name(package, "Counter", &result, &index, &matches, &error) ==
          UASSET_OK);
    CHECK(result == UASSET_LOOKUP_FOUND && index == 13U && matches == 1U);
    CHECK(uasset_package_find_name(package, "Missing", &result, &index, &matches, &error) ==
          UASSET_OK);
    CHECK(result == UASSET_LOOKUP_ABSENT && index == 13U && matches == 0U);

    uasset_object_kind kind = UASSET_OBJECT_IMPORT;
    index = 0xDEADBEEFU;
    CHECK(uasset_package_find_object_by_name(package, "Asset", &result, &kind, &index, &matches,
                                             &error) == UASSET_OK);
    CHECK(result == UASSET_LOOKUP_AMBIGUOUS && kind == UASSET_OBJECT_EXPORT && index == 0U &&
          matches == 2U);
    kind = UASSET_OBJECT_IMPORT;
    index = 0xDEADBEEFU;
    CHECK(uasset_package_find_object_by_name(package, "Object", &result, &kind, &index, &matches,
                                             &error) == UASSET_OK);
    CHECK(result == UASSET_LOOKUP_FOUND && kind == UASSET_OBJECT_IMPORT && index == 1U &&
          matches == 1U);

    kind = UASSET_OBJECT_IMPORT;
    index = 0xDEADBEEFU;
    CHECK(uasset_package_find_object_by_path(package, "/game/test.asset", &result, &kind, &index,
                                             &matches, &error) == UASSET_OK);
    CHECK(result == UASSET_LOOKUP_AMBIGUOUS && kind == UASSET_OBJECT_EXPORT && index == 0U &&
          matches == 2U);
    kind = UASSET_OBJECT_EXPORT;
    index = 0xDEADBEEFU;
    CHECK(uasset_package_find_object_by_path(package, "/Script/CoreUObject.Object", &result, &kind,
                                             &index, &matches, &error) == UASSET_OK);
    CHECK(result == UASSET_LOOKUP_FOUND && kind == UASSET_OBJECT_IMPORT && index == 1U &&
          matches == 1U);
    CHECK(uasset_package_find_object_by_path(package, "/Game/Test.Missing", &result, &kind, &index,
                                             &matches, &error) == UASSET_OK);
    CHECK(result == UASSET_LOOKUP_ABSENT && index == 1U && matches == 0U);
}

static void check_property_enumeration(uasset_package* package) {
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 2U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL && uasset_property_snapshot_count(snapshot) == 4U);
    if (snapshot == NULL) {
        return;
    }

    static const char* const GNames[] = {"Caption", "Counter", "Reference", "Numbers"};
    static const char* const GTypes[] = {"StrProperty", "IntProperty", "ObjectProperty",
                                         "ArrayProperty"};
    for (uint32_t ordinal = 0U; ordinal < 4U; ++ordinal) {
        uasset_property_info info = {0};
        CHECK(uasset_property_snapshot_get_info(snapshot, ordinal, &info, &error) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info));
        CHECK(info.ordinal == ordinal);
        CHECK(info.array_index == 0);
        CHECK(info.has_array_index == 0U);
        CHECK(string_equals(&info.name, GNames[ordinal]));
        CHECK(string_equals(&info.type_name, GTypes[ordinal]));
        uasset_string_release(&info.name);
        uasset_string_release(&info.type_name);
    }

    uasset_property_query query = {0};
    query.struct_size = sizeof(query);
    query.name = "Counter";
    uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
    uint32_t ordinal = 0xDEADBEEFU;
    uint32_t matches = 0U;
    CHECK(uasset_property_snapshot_find(snapshot, &query, &result, &ordinal, &matches, &error) ==
          UASSET_OK);
    CHECK(result == UASSET_LOOKUP_FOUND && ordinal == 1U && matches == 1U);

    query.has_array_index = 1U;
    query.array_index = 0;
    ordinal = 0xDEADBEEFU;
    CHECK(uasset_property_snapshot_find(snapshot, &query, &result, &ordinal, &matches, &error) ==
          UASSET_OK);
    CHECK(result == UASSET_LOOKUP_FOUND && ordinal == 1U && matches == 1U);
    query.array_index = 1;
    CHECK(uasset_property_snapshot_find(snapshot, &query, &result, &ordinal, &matches, &error) ==
          UASSET_OK);
    CHECK(result == UASSET_LOOKUP_ABSENT && ordinal == 1U && matches == 0U);

    query.has_array_index = 0U;
    query.name = "Missing";
    CHECK(uasset_property_snapshot_find(snapshot, &query, &result, &ordinal, &matches, &error) ==
          UASSET_OK);
    CHECK(result == UASSET_LOOKUP_ABSENT && matches == 0U);
    uasset_property_snapshot_release(snapshot);
}

static void check_decoded_tree(uasset_package* package) {
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 2U, &snapshot, &error) == UASSET_OK);
    if (snapshot == NULL) {
        return;
    }

    uasset_value_tree* tree = NULL;
    CHECK(uasset_property_snapshot_decode(package, snapshot, 1U, &tree, &error) == UASSET_OK);
    CHECK(tree != NULL && uasset_value_tree_node_count(tree) == 1U);
    if (tree != NULL) {
        uasset_value_node node = {0};
        CHECK(uasset_value_tree_get_node(tree, 0U, &node, &error) == UASSET_OK);
        CHECK(node.struct_size == sizeof(node));
        CHECK(node.category == UASSET_VALUE_CATEGORY_INTEGER);
        CHECK(node.role == UASSET_VALUE_NODE_ROLE_ROOT);
        CHECK(node.signed_integer == 7);
        CHECK(node.child_count == 0U);

        uasset_string field_name = {0};
        CHECK(uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_FIELD_NAME, &field_name,
                                         &error) == UASSET_OK);
        CHECK(string_equals(&field_name, "Counter"));
        uasset_string_release(&field_name);
        uasset_string ignored = {0};
        CHECK(uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_STRING, &ignored, &error) !=
              UASSET_OK);
        uasset_value_tree_release(tree);
        tree = NULL;
    }

    CHECK(uasset_property_snapshot_decode(package, snapshot, 0U, &tree, &error) == UASSET_OK);
    if (tree != NULL) {
        uasset_value_node node = {0};
        CHECK(uasset_value_tree_get_node(tree, 0U, &node, &error) == UASSET_OK);
        CHECK(node.category == UASSET_VALUE_CATEGORY_STRING);
        uasset_string text = {0};
        CHECK(uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_STRING, &text, &error) ==
              UASSET_OK);
        CHECK(string_equals(&text, "Hi"));
        uasset_string_release(&text);
        uasset_value_tree_release(tree);
        tree = NULL;
    }

    CHECK(uasset_property_snapshot_decode(package, snapshot, 2U, &tree, &error) == UASSET_OK);
    if (tree != NULL) {
        uasset_value_node node = {0};
        CHECK(uasset_value_tree_get_node(tree, 0U, &node, &error) == UASSET_OK);
        CHECK(node.category == UASSET_VALUE_CATEGORY_REFERENCE);
        uasset_string reference = {0};
        CHECK(uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_REFERENCE, &reference,
                                         &error) == UASSET_OK);
        CHECK(reference.length == 0U);
        uasset_string_release(&reference);
        uasset_value_tree_release(tree);
        tree = NULL;
    }

    CHECK(uasset_property_snapshot_decode(package, snapshot, 3U, &tree, &error) == UASSET_OK);
    if (tree != NULL) {
        uasset_value_node root = {0};
        CHECK(uasset_value_tree_get_node(tree, 0U, &root, &error) == UASSET_OK);
        CHECK(root.category == UASSET_VALUE_CATEGORY_ARRAY);
        CHECK(root.child_count == 2U);
        CHECK(root.first_child != UINT32_MAX);
        uint32_t child_index = root.first_child;
        int64_t expected_values[2] = {11, 22};
        for (uint32_t i = 0U; i < 2U && child_index != UINT32_MAX; ++i) {
            uasset_value_node child = {0};
            CHECK(uasset_value_tree_get_node(tree, child_index, &child, &error) == UASSET_OK);
            CHECK(child.category == UASSET_VALUE_CATEGORY_INTEGER);
            CHECK(child.role == UASSET_VALUE_NODE_ROLE_ELEMENT);
            CHECK(child.signed_integer == expected_values[i]);
            child_index = child.next_sibling;
        }
        CHECK(child_index == UINT32_MAX);
        uasset_value_tree_release(tree);
        tree = NULL;
    }
    uasset_property_snapshot_release(snapshot);

    /* BoolProperty decoding through the same immutable tree. */
    snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    if (snapshot != NULL) {
        CHECK(uasset_property_snapshot_decode(package, snapshot, 0U, &tree, &error) == UASSET_OK);
        if (tree != NULL) {
            uasset_value_node node = {0};
            CHECK(uasset_value_tree_get_node(tree, 0U, &node, &error) == UASSET_OK);
            CHECK(node.category == UASSET_VALUE_CATEGORY_BOOL && node.boolean == 1U);
            uasset_value_tree_release(tree);
        }
        uasset_property_snapshot_release(snapshot);
    }
}

static void check_edit_rejections(uasset_package* package, const uint8_t* original_bytes,
                                  size_t original_size) {
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 2U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL);
    if (snapshot == NULL) {
        return;
    }

    /* Resizing a string is rejected without changing the package. */
    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_STRING;
    edit.text = "Longer";
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, 0U, &edit, &error) != UASSET_OK);

    /* An edit kind that does not match the stored property is rejected. */
    edit = (uasset_property_edit){0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_BOOL;
    edit.boolean = 1U;
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, 1U, &edit, &error) != UASSET_OK);

    /* A snapshot from another package handle is rejected even if its bytes match. */
    uasset_package* other = open_bytes(original_bytes, original_size);
    CHECK(other != NULL);
    if (other != NULL) {
        CHECK(uasset_property_snapshot_apply_edit(other, snapshot, 1U, &edit, &error) ==
              UASSET_ERROR_PRESERVATION);
        uasset_package_release(other);
    }
    uasset_property_snapshot_release(snapshot);
}

static void write_and_reopen(uasset_package* package, int swapped) {
    (void)swapped;
    uasset_error error = {0};
    uint8_t* wire = NULL;
    size_t wire_size = 0U;
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(uasset_package_write_memory(package, NULL, &wire, &wire_size, &error) == UASSET_OK);
    CHECK(wire != NULL && wire_size > 0U);
    if (wire == NULL || wire_size == 0U) {
        uasset_buffer_release(wire);
        return;
    }
    uasset_package* reopened = open_bytes(wire, wire_size);
    uasset_buffer_release(wire);
    CHECK(reopened != NULL);
    if (reopened == NULL) {
        return;
    }
    check_package_metadata(reopened);

    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(reopened, 2U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL);
    if (snapshot == NULL) {
        uasset_package_release(reopened);
        return;
    }
    uasset_value_tree* tree = NULL;
    CHECK(uasset_property_snapshot_decode(reopened, snapshot, 1U, &tree, &error) == UASSET_OK);
    if (tree != NULL) {
        uasset_value_node node = {0};
        CHECK(uasset_value_tree_get_node(tree, 0U, &node, &error) == UASSET_OK);
        CHECK(node.category == UASSET_VALUE_CATEGORY_INTEGER && node.signed_integer == -12345);
        uasset_value_tree_release(tree);
        tree = NULL;
    }
    CHECK(uasset_property_snapshot_decode(reopened, snapshot, 0U, &tree, &error) == UASSET_OK);
    if (tree != NULL) {
        uasset_string text = {0};
        CHECK(uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_STRING, &text, &error) ==
              UASSET_OK);
        CHECK(string_equals(&text, "Yo"));
        uasset_string_release(&text);
        uasset_value_tree_release(tree);
        tree = NULL;
    }
    CHECK(uasset_property_snapshot_decode(reopened, snapshot, 3U, &tree, &error) == UASSET_OK);
    if (tree != NULL) {
        uasset_value_node root = {0};
        CHECK(uasset_value_tree_get_node(tree, 0U, &root, &error) == UASSET_OK);
        CHECK(root.category == UASSET_VALUE_CATEGORY_ARRAY && root.child_count == 2U);
        uint32_t child_index = root.first_child;
        int64_t expected_values[2] = {11, 22};
        for (uint32_t i = 0U; i < 2U && child_index != UINT32_MAX; ++i) {
            uasset_value_node child = {0};
            CHECK(uasset_value_tree_get_node(tree, child_index, &child, &error) == UASSET_OK);
            CHECK(child.category == UASSET_VALUE_CATEGORY_INTEGER &&
                  child.signed_integer == expected_values[i]);
            child_index = child.next_sibling;
        }
        uasset_value_tree_release(tree);
    }
    uasset_property_snapshot_release(snapshot);
    {
        uasset_property_snapshot* bool_snapshot = NULL;
        CHECK(uasset_package_read_properties(reopened, 0U, &bool_snapshot, &error) == UASSET_OK);
        CHECK(bool_snapshot != NULL && uasset_property_snapshot_count(bool_snapshot) == 2U);
        if (bool_snapshot != NULL) {
            uasset_value_tree* bool_tree = NULL;
            CHECK(uasset_property_snapshot_decode(reopened, bool_snapshot, 0U, &bool_tree,
                                                  &error) == UASSET_OK);
            if (bool_tree != NULL) {
                uasset_value_node node = {0};
                CHECK(uasset_value_tree_get_node(bool_tree, 0U, &node, &error) == UASSET_OK);
                CHECK(node.category == UASSET_VALUE_CATEGORY_BOOL && node.boolean == 1U);
                uasset_value_tree_release(bool_tree);
            }
            uasset_property_snapshot_release(bool_snapshot);
        }
    }
    uasset_package_release(reopened);
}

static void put_u32(uint8_t* out, size_t* at, uint32_t value) {
    out[(*at)++] = (uint8_t)(value & 0xFFU);
    out[(*at)++] = (uint8_t)((value >> 8U) & 0xFFU);
    out[(*at)++] = (uint8_t)((value >> 16U) & 0xFFU);
    out[(*at)++] = (uint8_t)((value >> 24U) & 0xFFU);
}

static void put_name(uint8_t* out, size_t* at, uint32_t index) {
    put_u32(out, at, index);
    put_u32(out, at, 0U);
}

static void put_type(uint8_t* out, size_t* at, uint32_t index, uint32_t children) {
    put_name(out, at, index);
    put_u32(out, at, children);
}

static void test_nested_numeric_edit(void) {
    static const char* const names[] = {
        "None",     "/Script/CoreUObject", "Package", "Class",       "Object", "Asset",
        "MyStruct", "/Game/Test",          "Data",    "IntProperty", "Value",  "StructProperty",
        "Other"};
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    for (size_t i = 0U; i < sizeof(names) / sizeof(names[0]); ++i) {
        uint32_t index = 0U;
        CHECK(uasset_package_add_name(package, names[i], &index, NULL) == UASSET_OK);
        CHECK(index == i);
    }
    uasset_import_info import = {0};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    uint32_t unused = 0U;
    CHECK(uasset_package_add_import(package, &import, &unused, NULL) == UASSET_OK);
    import.class_name.index = 3;
    import.object_name.index = 4;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package, &import, &unused, NULL) == UASSET_OK);

    uint8_t stream[256] = {0};
    size_t at = 0U;
    stream[at++] = 0U;
    put_name(stream, &at, 8U);
    put_type(stream, &at, 11U, 1U);
    put_type(stream, &at, 6U, 1U);
    put_type(stream, &at, 7U, 0U);
    const size_t size_pos = at;
    put_u32(stream, &at, 0U);
    stream[at++] = 0U;
    const size_t body_pos = at;
    put_name(stream, &at, 10U);
    put_type(stream, &at, 9U, 0U);
    put_u32(stream, &at, 4U);
    stream[at++] = 0U;
    put_u32(stream, &at, 5U);
    put_name(stream, &at, 12U);
    put_type(stream, &at, 9U, 0U);
    put_u32(stream, &at, 4U);
    stream[at++] = 0U;
    put_u32(stream, &at, 11U);
    put_name(stream, &at, 0U);
    const uint32_t body_size = (uint32_t)(at - body_pos);
    stream[size_pos + 0U] = (uint8_t)(body_size & 0xFFU);
    stream[size_pos + 1U] = (uint8_t)((body_size >> 8U) & 0xFFU);
    stream[size_pos + 2U] = (uint8_t)((body_size >> 16U) & 0xFFU);
    stream[size_pos + 3U] = (uint8_t)((body_size >> 24U) & 0xFFU);
    put_name(stream, &at, 0U);
    const size_t script_end = at;
    put_u32(stream, &at, 0U);

    uasset_export_info export_info = {0};
    export_info.class_index = -2;
    export_info.object_name.index = 5;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = (int64_t)script_end;
    uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package, &export_info, stream, at, &export_index, NULL) ==
          UASSET_OK);
    uint8_t* wire = NULL;
    size_t wire_size = 0U;
    CHECK(uasset_package_write_memory(package, NULL, &wire, &wire_size, NULL) == UASSET_OK);
    uasset_package_release(package);
    if (wire == NULL) {
        return;
    }
    package = open_bytes(wire, wire_size);
    uasset_buffer_release(wire);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL && uasset_property_snapshot_count(snapshot) == 1U);
    if (snapshot == NULL) {
        uasset_package_release(package);
        return;
    }
    uasset_value_tree* tree = NULL;
    CHECK(uasset_property_snapshot_decode(package, snapshot, 0U, &tree, &error) == UASSET_OK);
    CHECK(tree != NULL && uasset_value_tree_node_count(tree) == 3U);
    if (tree == NULL) {
        uasset_property_snapshot_release(snapshot);
        uasset_package_release(package);
        return;
    }
    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_INT64;
    edit.integer = 77;
    uasset_property_snapshot* identical_snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &identical_snapshot, &error) == UASSET_OK);
    CHECK(identical_snapshot != NULL);
    CHECK(uasset_property_snapshot_apply_nested_numeric_edit(
              package, identical_snapshot, tree, 1U, &edit, &error) == UASSET_ERROR_PRESERVATION);
    uasset_property_snapshot_release(identical_snapshot);
    CHECK(uasset_property_snapshot_apply_nested_numeric_edit(package, snapshot, tree, 0U, &edit,
                                                             &error) != UASSET_OK);
    CHECK(uasset_property_snapshot_apply_nested_numeric_edit(package, snapshot, tree, 1U, &edit,
                                                             &error) == UASSET_OK);
    uasset_property_snapshot* fresh_snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &fresh_snapshot, &error) == UASSET_OK);
    CHECK(fresh_snapshot != NULL);
    CHECK(uasset_property_snapshot_apply_nested_numeric_edit(
              package, fresh_snapshot, tree, 1U, &edit, &error) == UASSET_ERROR_PRESERVATION);
    uasset_value_tree* fresh_tree = NULL;
    if (fresh_snapshot != NULL) {
        CHECK(uasset_property_snapshot_decode(package, fresh_snapshot, 0U, &fresh_tree, &error) ==
              UASSET_OK);
        CHECK(fresh_tree != NULL);
        edit.integer = 88;
        CHECK(uasset_property_snapshot_apply_nested_numeric_edit(
                  package, fresh_snapshot, fresh_tree, 1U, &edit, &error) == UASSET_OK);
    }
    uasset_value_tree_release(fresh_tree);
    uasset_property_snapshot_release(fresh_snapshot);
    fresh_snapshot = NULL;
    fresh_tree = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &fresh_snapshot, &error) == UASSET_OK);
    if (fresh_snapshot != NULL) {
        CHECK(uasset_property_snapshot_decode(package, fresh_snapshot, 0U, &fresh_tree, &error) ==
              UASSET_OK);
        edit.integer = 22;
        CHECK(fresh_tree != NULL);
        CHECK(uasset_property_snapshot_apply_nested_numeric_edit(
                  package, fresh_snapshot, fresh_tree, 2U, &edit, &error) == UASSET_OK);
        CHECK(uasset_property_snapshot_apply_nested_numeric_edit(package, fresh_snapshot,
                                                                 fresh_tree, 2U, &edit, &error) ==
              UASSET_ERROR_PRESERVATION);
    }
    uasset_value_tree_release(fresh_tree);
    uasset_property_snapshot_release(fresh_snapshot);
    uasset_value_tree_release(tree);
    uasset_property_snapshot_release(snapshot);

    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    wire = NULL;
    wire_size = 0U;
    CHECK(uasset_package_write_memory(package, NULL, &wire, &wire_size, &error) == UASSET_OK);
    uasset_package_release(package);
    if (wire == NULL) {
        return;
    }
    package = open_bytes(wire, wire_size);
    uasset_buffer_release(wire);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    tree = NULL;
    if (snapshot != NULL) {
        CHECK(uasset_property_snapshot_decode(package, snapshot, 0U, &tree, &error) == UASSET_OK);
    }
    if (tree != NULL) {
        uasset_value_node node = {0};
        CHECK(uasset_value_tree_get_node(tree, 1U, &node, &error) == UASSET_OK);
        CHECK(node.category == UASSET_VALUE_CATEGORY_INTEGER && node.signed_integer == 88);
        node = (uasset_value_node){0};
        CHECK(uasset_value_tree_get_node(tree, 2U, &node, &error) == UASSET_OK);
        CHECK(node.category == UASSET_VALUE_CATEGORY_INTEGER && node.signed_integer == 22);
    }
    uasset_value_tree_release(tree);
    uasset_property_snapshot_release(snapshot);
    uasset_package_release(package);
}

static void check_fstring_resize_round_trip(int swapped) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    size_t script_end = 0U;
    uasset_test_build_c_abi_acceptance_proof_package(swapped, &bytes, &size, &script_end);
    CHECK(bytes != NULL && size > 0U && script_end > 0U);
    if (bytes == NULL) {
        return;
    }
    uasset_package* package = open_bytes(bytes, size);
    uasset_buffer_release(bytes);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    if (snapshot == NULL) {
        uasset_package_release(package);
        return;
    }
    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_STRING;
    edit.text = "Enlarged text";
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, 0U, &edit, &error) == UASSET_OK);
    uasset_property_snapshot_release(snapshot);
    if (error.code != 0U) {
        uasset_package_release(package);
        return;
    }
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    uint8_t* wire = NULL;
    size_t wire_size = 0U;
    CHECK(uasset_package_write_memory(package, NULL, &wire, &wire_size, &error) == UASSET_OK);
    uasset_package_release(package);
    if (wire == NULL) {
        return;
    }
    uasset_package* reopened = open_bytes(wire, wire_size);
    uasset_buffer_release(wire);
    CHECK(reopened != NULL);
    if (reopened == NULL) {
        return;
    }
    uasset_property_snapshot* resized_snapshot = NULL;
    CHECK(uasset_package_read_properties(reopened, 0U, &resized_snapshot, &error) == UASSET_OK);
    if (resized_snapshot != NULL) {
        uasset_value_tree* tree = NULL;
        CHECK(uasset_property_snapshot_decode(reopened, resized_snapshot, 0U, &tree, &error) ==
              UASSET_OK);
        if (tree != NULL) {
            uasset_string text = {0};
            CHECK(uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_STRING, &text, &error) ==
                  UASSET_OK);
            CHECK(string_equals(&text, "Enlarged text"));
            uasset_string_release(&text);
            uasset_value_tree_release(tree);
        }
        uasset_property_snapshot_release(resized_snapshot);
    }
    uasset_package_release(reopened);
}

static int check_decoded_bool(uasset_package* package, uint8_t expected) {
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    if (uasset_package_read_properties(package, 0U, &snapshot, &error) != UASSET_OK ||
        snapshot == NULL || uasset_property_snapshot_count(snapshot) != 2U) {
        CHECK(0);
        uasset_property_snapshot_release(snapshot);
        return 0;
    }
    uasset_value_tree* tree = NULL;
    int decoded = uasset_property_snapshot_decode(package, snapshot, 0U, &tree, &error);
    if (decoded != UASSET_OK || tree == NULL) {
        fprintf(stderr, "bool decode failed: %s\n", error.message);
        CHECK(decoded == UASSET_OK);
        uasset_value_tree_release(tree);
        uasset_property_snapshot_release(snapshot);
        return 0;
    }
    uasset_value_node node = {0};
    uasset_status node_status = uasset_value_tree_get_node(tree, 0U, &node, &error);
    if (node_status != UASSET_OK) {
        fprintf(stderr, "bool node failed: %s\n", error.message);
    }
    int matched = node_status == UASSET_OK && node.category == UASSET_VALUE_CATEGORY_BOOL &&
                  node.boolean == expected;
    if (!matched) {
        fprintf(stderr, "bool node: status=%u category=%u boolean=%u expected=%u\n",
                (unsigned)node_status, (unsigned)node.category, (unsigned)node.boolean,
                (unsigned)expected);
    }
    CHECK(matched);
    uasset_value_tree_release(tree);
    uasset_property_snapshot_release(snapshot);
    return matched;
}

static void check_bool_round_trip(uasset_package* package) {
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL && uasset_property_snapshot_count(snapshot) == 2U);
    if (snapshot == NULL) {
        return;
    }
    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_BOOL;

    edit.boolean = 0U;
    uasset_status apply_false =
        uasset_property_snapshot_apply_edit(package, snapshot, 0U, &edit, &error);
    if (apply_false != UASSET_OK) {
        fprintf(stderr, "bool false edit failed: %s\n", error.message);
    }
    CHECK(apply_false == UASSET_OK);
    uasset_property_snapshot_release(snapshot);
    snapshot = NULL;
    check_decoded_bool(package, 0U);

    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL);
    if (snapshot != NULL) {
        edit.boolean = 1U;
        uasset_status apply_true =
            uasset_property_snapshot_apply_edit(package, snapshot, 0U, &edit, &error);
        if (apply_true != UASSET_OK) {
            fprintf(stderr, "bool true edit failed: %s\n", error.message);
        }
        CHECK(apply_true == UASSET_OK);
        uasset_property_snapshot_release(snapshot);
    }
    check_decoded_bool(package, 1U);
}

static void run_workflow(int swapped) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    size_t script_end = 0U;
    uint8_t opaque[4] = {0};
    uasset_test_build_c_abi_acceptance_package(swapped, &bytes, &size, &script_end, opaque);
    CHECK(bytes != NULL && size > 0U && script_end > 0U);
    if (bytes == NULL) {
        return;
    }

    uasset_package* package = open_bytes(bytes, size);
    CHECK(package != NULL);
    if (package == NULL) {
        uasset_buffer_release(bytes);
        return;
    }

    check_package_metadata(package);
    check_object_metadata(package);
    check_lookup(package);
    check_property_enumeration(package);
    check_decoded_tree(package);
    check_edit_rejections(package, bytes, size);
    check_bool_round_trip(package);

    /* Successive edits require re-reading the snapshot after each change. */
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 2U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL);
    if (snapshot != NULL) {
        uasset_property_edit edit = {0};
        edit.struct_size = sizeof(edit);
        edit.kind = UASSET_PROPERTY_EDIT_INT64;
        edit.integer = -12345;
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, 1U, &edit, &error) ==
              UASSET_OK);
        /* The retained snapshot is stale after the first edit. */
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, 1U, &edit, &error) ==
              UASSET_ERROR_PRESERVATION);
        uasset_property_snapshot_release(snapshot);
        snapshot = NULL;
    }

    CHECK(uasset_package_read_properties(package, 2U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL);
    if (snapshot != NULL) {
        uasset_property_edit edit = {0};
        edit.struct_size = sizeof(edit);
        edit.kind = UASSET_PROPERTY_EDIT_STRING;
        edit.text = "Yo";
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, 0U, &edit, &error) ==
              UASSET_OK);
        uasset_property_snapshot_release(snapshot);
        snapshot = NULL;
    }

    check_package_metadata(package);
    write_and_reopen(package, swapped);
    uasset_package_release(package);
    uasset_buffer_release(bytes);
}

int main(void) {
    run_workflow(0);
    run_workflow(1);
    check_fstring_resize_round_trip(0);
    check_fstring_resize_round_trip(1);
    test_nested_numeric_edit();
    if (GFailures != 0) {
        fprintf(stderr, "%u simple property workflow check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.package.simple_property_workflow\n");
    return 0;
}
