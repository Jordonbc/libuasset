// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_stream_write.h>

#include <stdio.h>
#include <string.h>

#include "support/property/tagged_reconstruction_fixture.h"
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum { TARGET_EXPORT = 0, SIBLING_ORDINAL = 1 };

static int GFailures;

/** Create, write and independently reopen a synthetic one-export fixture. */
static uasset_package* fresh(const recon_bytes* body) {
    uasset_package* source = uasset_package_create(NULL);
    uint8_t* bytes = NULL;
    size_t extent = 0;
    uasset_package* package = NULL;
    if (source != NULL && re_add_exports(source, body, NULL, 0U) == UASSET_OK &&
        uasset_package_write_memory(source, NULL, &bytes, &extent, NULL) == UASSET_OK) {
        uasset_open_options options;
        uasset_open_options_init(&options);
        options.verify_saved_hash = 1U;
        package = uasset_package_open_memory(bytes, extent, &options, NULL);
    }
    CHECK(package != NULL);
    uasset_package_release(source);
    uasset_buffer_release(bytes);
    return package;
}

static void add_names(uasset_package* package, const char* const* names, size_t count) {
    for (size_t index = 0; index < count; ++index) {
        uint32_t added = 0;
        CHECK(uasset_package_add_name(package, names[index], &added, NULL) == UASSET_OK);
    }
}

static void test_encoding_vectors(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    static const char* const names[] = {"None", "Count", "IntProperty", "bEnabled", "BoolProperty"};
    add_names(package, names, sizeof names / sizeof *names);

    const uasset_property_type_node int_nodes[] = {{{2, 0}, 0}};
    const uasset_property_type_node bool_nodes[] = {{{4, 0}, 0}};
    static const uint8_t int_tag[25] = {1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0,
                                        0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0};
    static const uint8_t bool_tag[25] = {3, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0,   0,
                                         0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10};
    static const uint8_t int_stream[38] = {0x00, 1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0,
                                           0,    0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0,
                                           0x2a, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    uasset_property_tag_desc count_desc;
    memset(&count_desc, 0, sizeof count_desc);
    count_desc.struct_size = sizeof count_desc;
    count_desc.name.index = 1;
    count_desc.type_nodes = int_nodes;
    count_desc.type_node_count = 1;

    uint8_t* encoded = NULL;
    size_t size = 0;
    CHECK(uasset_package_encode_property_tag(package, &count_desc, 4U, &encoded, &size, NULL) ==
              UASSET_OK &&
          size == sizeof int_tag && encoded != NULL && memcmp(encoded, int_tag, size) == 0);

    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;

    uasset_property_tag_desc bool_desc;
    memset(&bool_desc, 0, sizeof bool_desc);
    bool_desc.struct_size = sizeof bool_desc;
    bool_desc.name.index = 3;
    bool_desc.type_nodes = bool_nodes;
    bool_desc.type_node_count = 1;
    bool_desc.bool_true = 1;
    CHECK(uasset_package_encode_property_tag(package, &bool_desc, 0U, &encoded, &size, NULL) ==
              UASSET_OK &&
          size == sizeof bool_tag && encoded != NULL && memcmp(encoded, bool_tag, size) == 0);
    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;

    // Zero-length bool value may pass a NULL value pointer without pointer arithmetic.
    const uasset_property_stream_entry bool_entries[] = {{&bool_desc, NULL, 0}};
    uasset_property_stream_desc bool_stream_desc;
    memset(&bool_stream_desc, 0, sizeof bool_stream_desc);
    bool_stream_desc.struct_size = sizeof bool_stream_desc;
    bool_stream_desc.entries = bool_entries;
    bool_stream_desc.entry_count = 1;
    CHECK(uasset_package_encode_property_stream(package, &bool_stream_desc, &encoded, &size,
                                                NULL) == UASSET_OK &&
          size == sizeof bool_tag + 8U && encoded != NULL &&
          memcmp(encoded, bool_tag, sizeof bool_tag) == 0);
    if (encoded != NULL && size == sizeof bool_tag + 8U) {
        size_t zero_index = 0;
        for (; zero_index < 8U; ++zero_index) {
            if (encoded[sizeof bool_tag + zero_index] != 0U)
                break;
        }
        CHECK(zero_index == 8U);
    }
    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;

    const uint8_t int_value[4] = {0x2a, 0, 0, 0};
    const uasset_property_stream_entry entries[] = {{&count_desc, int_value, sizeof int_value}};
    uasset_property_stream_desc stream_desc;
    memset(&stream_desc, 0, sizeof stream_desc);
    stream_desc.struct_size = sizeof stream_desc;
    stream_desc.class_stream = 1;
    stream_desc.entries = entries;
    stream_desc.entry_count = 1;
    CHECK(uasset_package_encode_property_stream(package, &stream_desc, &encoded, &size, NULL) ==
              UASSET_OK &&
          size == sizeof int_stream && encoded != NULL && memcmp(encoded, int_stream, size) == 0);
    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;

    // Independent TV-06 complete type tree vector with indices 1..4.
    uasset_package_release(package);
    package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    static const char* const tree_names[] = {"None", "ArrayProperty", "StructProperty", "FMyStruct",
                                             "MyGame"};
    add_names(package, tree_names, sizeof tree_names / sizeof *tree_names);
    const uasset_property_type_node tree_nodes[] = {
        {{1, 0}, 1}, {{2, 0}, 1}, {{3, 0}, 1}, {{4, 0}, 0}};
    static const uint8_t tree_expected[48] = {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0,
                                              0, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0,
                                              1, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(uasset_package_encode_property_type_tree(package, tree_nodes, 4U, &encoded, &size,
                                                   NULL) == UASSET_OK &&
          size == sizeof tree_expected && encoded != NULL &&
          memcmp(encoded, tree_expected, size) == 0);
    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;

    // Malformed nodes, unknown flags and oversized Size refuse without touching outputs.
    const uasset_property_type_node bad_tree[] = {{{1, 0}, 2}, {{2, 0}, 0}};
    uint8_t* sentinel = (uint8_t*)&GFailures;
    size_t sentinel_size = 77U;
    CHECK(uasset_package_encode_property_type_tree(package, bad_tree, 2U, &sentinel, &sentinel_size,
                                                   NULL) != UASSET_OK &&
          sentinel == (uint8_t*)&GFailures && sentinel_size == 77U);
    uasset_property_tag_desc missing_desc = count_desc;
    missing_desc.name.index = 999;
    CHECK(uasset_package_encode_property_tag(package, &missing_desc, 4U, &encoded, &size, NULL) !=
          UASSET_OK);
    count_desc.flags = 0x40U;
    CHECK(uasset_package_encode_property_tag(package, &count_desc, 4U, &encoded, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    count_desc.flags = 0U;
    CHECK(uasset_package_encode_property_tag(package, &count_desc, 0x80000000U, &encoded, &size,
                                             NULL) != UASSET_OK);
    uasset_package_release(package);
}

static void test_encoding_features(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    static const char* const names[] = {"None",     "Count",        "IntProperty",
                                        "bEnabled", "BoolProperty", "Value",
                                        "Skipped",  "Label",        "StrProperty"};
    add_names(package, names, sizeof names / sizeof *names);

    const uasset_property_type_node int_nodes[] = {{{2, 0}, 0}};
    const uasset_property_type_node skipped_nodes[] = {{{7, 0}, 0}};
    const uasset_property_type_node str_nodes[] = {{{9, 0}, 0}};
    uasset_property_tag_desc skipped;
    memset(&skipped, 0, sizeof skipped);
    skipped.struct_size = sizeof skipped;
    skipped.name.index = 6;
    skipped.type_nodes = skipped_nodes;
    skipped.type_node_count = 1U;
    skipped.skipped_serialize = 1U;
    skipped.flags = 0x20U;
    static const uint8_t skipped_tag[25] = {6, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0,   0,
                                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x20};
    uint8_t* encoded = NULL;
    size_t size = 0;
    CHECK(uasset_package_encode_property_tag(package, &skipped, 0U, &encoded, &size, NULL) ==
              UASSET_OK &&
          size == sizeof skipped_tag && encoded != NULL && memcmp(encoded, skipped_tag, size) == 0);
    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;
    CHECK(uasset_package_encode_property_tag(package, &skipped, 1U, &encoded, &size, NULL) !=
          UASSET_OK);

    uasset_property_tag_desc extension;
    memset(&extension, 0, sizeof extension);
    extension.struct_size = sizeof extension;
    extension.name.index = 5;
    extension.type_nodes = int_nodes;
    extension.type_node_count = 1U;
    extension.flags = 0x04U;
    extension.has_extensions = 1U;
    extension.extension_mask = 0x06U;
    extension.overridden_property_operation = 3U;
    extension.experimental_overridable_logic = 1U;
    extension.experimental_external_objects = 1U;
    static const uint8_t extension_tag[35] = {5,    0,    0,    0, 0, 0, 0, 0, 2, 0, 0, 0,
                                              0,    0,    0,    0, 0, 0, 0, 0, 4, 0, 0, 0,
                                              0x04, 0x06, 0x03, 1, 0, 0, 0, 1, 0, 0, 0};
    CHECK(uasset_package_encode_property_tag(package, &extension, 4U, &encoded, &size, NULL) ==
              UASSET_OK &&
          size == sizeof extension_tag && encoded != NULL &&
          memcmp(encoded, extension_tag, size) == 0);
    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;
    extension.extension_mask = 0x01U;
    CHECK(uasset_package_encode_property_tag(package, &extension, 4U, &encoded, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    extension.extension_mask = 0x06U;
    extension.overridden_property_operation = 7U;
    CHECK(uasset_package_encode_property_tag(package, &extension, 4U, &encoded, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_property_tag_desc count;
    memset(&count, 0, sizeof count);
    count.struct_size = sizeof count;
    count.name.index = 1;
    count.type_nodes = int_nodes;
    count.type_node_count = 1U;
    const uint8_t int_value[4] = {0x2A, 0, 0, 0};
    const uasset_property_stream_entry entries[] = {{&count, int_value, sizeof int_value}};
    uasset_property_stream_desc stream;
    memset(&stream, 0, sizeof stream);
    stream.struct_size = sizeof stream;
    stream.class_stream = 1U;
    stream.root_control_mask = 0x02U;
    stream.has_overridden_operation = 1U;
    stream.overridden_property_operation = 4U;
    stream.entries = entries;
    stream.entry_count = 1U;
    static const uint8_t overridden_stream[39] = {0x02, 0x04, 1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0,
                                                  0,    0,    0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0,
                                                  0,    0x2A, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(uasset_package_encode_property_stream(package, &stream, &encoded, &size, NULL) ==
              UASSET_OK &&
          size == sizeof overridden_stream && encoded != NULL &&
          memcmp(encoded, overridden_stream, size) == 0);
    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;
    stream.root_control_mask = 0x04U;
    CHECK(uasset_package_encode_property_stream(package, &stream, &encoded, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    stream.root_control_mask = 0U;
    stream.has_overridden_operation = 0U;
    stream.overridden_property_operation = 0U;
    stream.class_stream = 0U;
    CHECK(uasset_package_encode_property_stream(package, &stream, &encoded, &size, NULL) ==
          UASSET_OK);
    uasset_buffer_release(encoded);
    encoded = NULL;
    size = 0;
    (void)str_nodes;
    uasset_package_release(package);
}

static void make_str_descriptor(uasset_property_tag_desc* desc,
                                const uasset_property_type_node* node);

static void test_retype_package_edit(void) {
    const recon_bytes value = re_nested_value("abc", 0);
    const recon_bytes body = re_export(&value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* package = fresh(&body);
    if (package == NULL)
        return;
    const uasset_property_type_node str_node[] = {{{RE_STRING, 0}, 0}};
    uasset_property_tag_desc str_desc;
    make_str_descriptor(&str_desc, str_node);
    const uint8_t text_value[7] = {3, 0, 0, 0, 'h', 'i', 0};
    CHECK(uasset_package_replace_tagged_property(package, TARGET_EXPORT, 0U, &str_desc, text_value,
                                                 sizeof text_value, NULL) == UASSET_OK);
    uasset_object_property_frame frame;
    uasset_tagged_property_list* list = NULL;
    memset(&frame, 0, sizeof frame);
    CHECK(uasset_package_read_export_properties(package, TARGET_EXPORT, &frame, &list, NULL) ==
              UASSET_OK &&
          list != NULL && uasset_tagged_property_list_count(list) == 2U);
    if (list != NULL) {
        uasset_tagged_property_info info;
        memset(&info, 0, sizeof info);
        CHECK(uasset_tagged_property_list_get(list, 0U, &info, NULL) == UASSET_OK);
        CHECK(info.name.index == RE_LATER && info.root_type.index == RE_STRING &&
              info.value_size == sizeof text_value);
        memset(&info, 0, sizeof info);
        CHECK(uasset_tagged_property_list_get(list, 1U, &info, NULL) == UASSET_OK);
        CHECK(info.root_type.index == RE_INT && info.value_size == 4U);
    }
    uasset_tagged_property_list_release(list);
    CHECK(uasset_package_remove_tagged_property(package, TARGET_EXPORT, 0U, NULL) == UASSET_OK);
    uasset_tagged_property_list* after = NULL;
    memset(&frame, 0, sizeof frame);
    CHECK(uasset_package_read_export_properties(package, TARGET_EXPORT, &frame, &after, NULL) ==
              UASSET_OK &&
          after != NULL && uasset_tagged_property_list_count(after) == 1U);
    if (after != NULL) {
        uasset_tagged_property_info info;
        memset(&info, 0, sizeof info);
        CHECK(uasset_tagged_property_list_get(after, 0U, &info, NULL) == UASSET_OK);
        CHECK(info.root_type.index == RE_INT && info.value_size == 4U);
    }
    uasset_tagged_property_list_release(after);
    uasset_package_release(package);
}

static void make_int_descriptor(uasset_property_tag_desc* desc,
                                const uasset_property_type_node* node) {
    memset(desc, 0, sizeof *desc);
    desc->struct_size = sizeof *desc;
    desc->name.index = RE_SIBLING;
    desc->type_nodes = node;
    desc->type_node_count = 1U;
}

static void make_str_descriptor(uasset_property_tag_desc* desc,
                                const uasset_property_type_node* node) {
    memset(desc, 0, sizeof *desc);
    desc->struct_size = sizeof *desc;
    desc->name.index = RE_LATER;
    desc->type_nodes = node;
    desc->type_node_count = 1U;
}

static void test_package_edits(const char* path, int swapped) {
    const recon_bytes old_value = re_nested_value("abc", swapped);
    const recon_bytes body = re_export(&old_value, swapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* package = fresh(&body);
    if (package == NULL)
        return;

    const uint8_t* original = NULL;
    size_t original_size = 0;
    CHECK(uasset_package_get_export_payload(package, TARGET_EXPORT, &original, &original_size,
                                            NULL) == UASSET_OK);

    uasset_object_property_frame frame;
    uasset_tagged_property_list* list = NULL;
    memset(&frame, 0, sizeof frame);
    CHECK(uasset_package_read_export_properties(package, TARGET_EXPORT, &frame, &list, NULL) ==
              UASSET_OK &&
          list != NULL && uasset_tagged_property_list_count(list) == 2U);
    uasset_tagged_property_info sibling_info;
    memset(&sibling_info, 0, sizeof sibling_info);
    CHECK(uasset_tagged_property_list_get(list, SIBLING_ORDINAL, &sibling_info, NULL) == UASSET_OK);
    uasset_tagged_property_list_release(list);

    const uasset_property_type_node int_node[] = {{{RE_INT, 0}, 0}};
    uasset_property_tag_desc int_desc;
    make_int_descriptor(&int_desc, int_node);
    const uint8_t new_int[4] = {swapped ? 0 : 0x2a, swapped ? 0 : 0, swapped ? 0 : 0,
                                swapped ? 0x2a : 0};
    CHECK(uasset_package_replace_tagged_property(package, TARGET_EXPORT, SIBLING_ORDINAL, &int_desc,
                                                 new_int, sizeof new_int, NULL) == UASSET_OK);
    {
        const uint8_t* after = NULL;
        size_t after_size = 0;
        CHECK(uasset_package_get_export_payload(package, TARGET_EXPORT, &after, &after_size,
                                                NULL) == UASSET_OK &&
              after_size == original_size);
        if (after_size == original_size && after != NULL) {
            for (size_t index = 0; index < after_size; ++index) {
                const int in_value = index >= sibling_info.value_offset &&
                                     index < sibling_info.value_offset + sizeof new_int;
                if (in_value) {
                    const size_t offset = index - (size_t)sibling_info.value_offset;
                    CHECK(after[index] == new_int[offset]);
                } else {
                    CHECK(after[index] == original[index]);
                }
            }
        }
    }

    // Invalid value bytes and malformed descriptors keep the export untouched.
    const uint8_t bad_int[2] = {1, 2};
    CHECK(uasset_package_replace_tagged_property(package, TARGET_EXPORT, SIBLING_ORDINAL, &int_desc,
                                                 bad_int, sizeof bad_int, NULL) != UASSET_OK);
    uasset_property_tag_desc bad_desc = int_desc;
    bad_desc.flags = 0x40U;
    CHECK(uasset_package_replace_tagged_property(package, TARGET_EXPORT, SIBLING_ORDINAL, &bad_desc,
                                                 new_int, sizeof new_int,
                                                 NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    {
        const uint8_t* unchanged = NULL;
        size_t unchanged_size = 0;
        CHECK(uasset_package_get_export_payload(package, TARGET_EXPORT, &unchanged, &unchanged_size,
                                                NULL) == UASSET_OK);
        CHECK(unchanged_size == original_size && unchanged != NULL);
        if (unchanged_size == original_size && unchanged != NULL) {
            CHECK(unchanged[(size_t)sibling_info.value_offset] == new_int[0]);
        }
    }

    // Insert a StrProperty before the None terminator (ordinal == entry count == 2).
    const uasset_property_type_node str_node[] = {{{RE_STRING, 0}, 0}};
    uasset_property_tag_desc str_desc;
    make_str_descriptor(&str_desc, str_node);
    const uint8_t text_value[7] = {
        swapped ? 0 : 3, swapped ? 0 : 0, swapped ? 0 : 0, swapped ? 3 : 0, 'h', 'i', 0};
    CHECK(uasset_package_insert_tagged_property(package, TARGET_EXPORT, 2U, &str_desc, text_value,
                                                sizeof text_value, NULL) == UASSET_OK);
    uasset_object_property_frame grown_frame;
    uasset_tagged_property_list* grown = NULL;
    memset(&grown_frame, 0, sizeof grown_frame);
    CHECK(uasset_package_read_export_properties(package, TARGET_EXPORT, &grown_frame, &grown,
                                                NULL) == UASSET_OK &&
          grown != NULL && uasset_tagged_property_list_count(grown) == 3U);
    if (grown != NULL) {
        uasset_tagged_property_info info;
        memset(&info, 0, sizeof info);
        CHECK(uasset_tagged_property_list_get(grown, 2U, &info, NULL) == UASSET_OK);
        CHECK(info.name.index == RE_LATER && info.root_type.index == RE_STRING &&
              info.value_size == sizeof text_value);
    }
    uasset_tagged_property_list_release(grown);

    // Remove the inserted entry; stream returns to two properties with intact sibling.
    CHECK(uasset_package_remove_tagged_property(package, TARGET_EXPORT, 2U, NULL) == UASSET_OK);
    uasset_object_property_frame shrunk_frame;
    uasset_tagged_property_list* shrunk = NULL;
    memset(&shrunk_frame, 0, sizeof shrunk_frame);
    CHECK(uasset_package_read_export_properties(package, TARGET_EXPORT, &shrunk_frame, &shrunk,
                                                NULL) == UASSET_OK &&
          shrunk != NULL && uasset_tagged_property_list_count(shrunk) == 2U);
    uasset_tagged_property_list_release(shrunk);

    CHECK(uasset_package_remove_tagged_property(package, TARGET_EXPORT, 99U, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_insert_tagged_property(package, TARGET_EXPORT, 99U, &str_desc, text_value,
                                                sizeof text_value, NULL) != UASSET_OK);

    // Edits remain transactional when the existing package writer refuses relocation.
    // Detached encoding accepts arbitrary kinds while package edits stay exact-frame only.
    CHECK(uasset_package_write_file(package, path, NULL, NULL) == UASSET_OK);
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1U;
    uasset_package* reopened = uasset_package_open_file(path, &options, NULL);
    CHECK(reopened != NULL);
    if (reopened != NULL) {
        uasset_object_property_frame reopened_frame;
        uasset_tagged_property_list* reopened_list = NULL;
        memset(&reopened_frame, 0, sizeof reopened_frame);
        CHECK(uasset_package_read_export_properties(reopened, TARGET_EXPORT, &reopened_frame,
                                                    &reopened_list, NULL) == UASSET_OK &&
              reopened_list != NULL && uasset_tagged_property_list_count(reopened_list) == 2U);
        uasset_tagged_property_list_release(reopened_list);
    }
    uasset_package_release(reopened);
    uasset_package_release(package);
}

int main(int argc, char** argv) {
    if (argc != 2)
        return 1;
    test_encoding_vectors();
    test_encoding_features();
    test_package_edits(argv[1], 0);
    test_retype_package_edit();
    remove(argv[1]);
    return GFailures != 0;
}
