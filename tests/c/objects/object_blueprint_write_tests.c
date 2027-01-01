// SPDX-License-Identifier: MPL-2.0

#include "support/blueprint/blueprint_fixture.h"
#include "support/blueprint/blueprint_write_fixture.h"
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_object_write.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>

static void test_reflected_property_set(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    uint32_t i = 0U;
    static const char* const names[] = {"None", "IntProperty", "A", "B", "C", "D"};
    for (uint32_t n = 0U; n < sizeof names / sizeof names[0]; ++n)
        CHECK(uasset_package_add_name(package, names[n], &i, NULL) == UASSET_OK && i == n);

    uasset_property_type_node type_node;
    memset(&type_node, 0, sizeof type_node);
    type_node.name.index = 1;
    type_node.inner_count = 0;
    uasset_property_tag_desc tags[4];
    memset(tags, 0, sizeof tags);
    for (uint32_t n = 0U; n < 4U; ++n) {
        tags[n].struct_size = (uint32_t)sizeof tags[n];
        tags[n].name.index = (int32_t)(n + 2U);
        tags[n].type_nodes = &type_node;
        tags[n].type_node_count = 1U;
    }
    const uint8_t values[4][4] = {{5, 0, 0, 0}, {6, 0, 0, 0}, {7, 0, 0, 0}, {8, 0, 0, 0}};
    const uint8_t defaults[4][4] = {{5, 0, 0, 0}, {5, 0, 0, 0}, {7, 0, 0, 0}, {0, 0, 0, 0}};
    uasset_property_stream_entry entries[4];
    memset(entries, 0, sizeof entries);
    for (uint32_t n = 0U; n < 4U; ++n) {
        entries[n].tag = &tags[n];
        entries[n].value = values[n];
        entries[n].value_size = 4U;
    }
    uasset_reflected_property_rule rules[4];
    memset(rules, 0, sizeof rules);
    rules[0].flags = UASSET_REFLECTED_RULE_OMIT_IF_EQUAL;
    rules[0].default_value = defaults[0];
    rules[0].default_value_size = 4U;
    rules[1].flags = UASSET_REFLECTED_RULE_OMIT_IF_EQUAL;
    rules[1].default_value = defaults[1];
    rules[1].default_value_size = 4U;
    rules[2].flags = UASSET_REFLECTED_RULE_SKIP_IF_EQUAL;
    rules[2].default_value = defaults[2];
    rules[2].default_value_size = 4U;
    rules[3].flags = UASSET_REFLECTED_RULE_TRANSIENT;
    uasset_property_stream_desc stream;
    memset(&stream, 0, sizeof stream);
    stream.struct_size = (uint32_t)sizeof stream;
    stream.class_stream = 1U;
    stream.entries = entries;
    stream.entry_count = 4U;

    uint8_t* out = NULL;
    size_t out_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_package_encode_reflected_property_stream(package, &stream, rules, 4U, &out,
                                                          &out_size, &error) == UASSET_OK);
    wire_buf expected;
    memset(&expected, 0, sizeof expected);
    put_u8(&expected, 0U);      /* root class control */
    put_name(&expected, 3U, 0); /* B */
    put_name(&expected, 1U, 0);
    put_i32(&expected, 0);
    put_i32(&expected, 4);
    put_u8(&expected, 0U);
    put_bytes(&expected, values[1], 4U);
    put_name(&expected, 4U, 0); /* C */
    put_name(&expected, 1U, 0);
    put_i32(&expected, 0);
    put_i32(&expected, 0);
    put_u8(&expected, 0x20U);   /* SkippedSerialize */
    put_name(&expected, 0U, 0); /* None */
    CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);
    uasset_buffer_release(out);

    /* No rules means every entry is emitted unchanged by the stream encoder. */
    uint8_t* plain = NULL;
    size_t plain_size = 0U;
    uint8_t* filtered = NULL;
    size_t filtered_size = 0U;
    CHECK(uasset_package_encode_property_stream(package, &stream, &plain, &plain_size, &error) ==
          UASSET_OK);
    CHECK(uasset_package_encode_reflected_property_stream(package, &stream, NULL, 0U, &filtered,
                                                          &filtered_size, &error) == UASSET_OK);
    CHECK(plain_size == filtered_size && memcmp(plain, filtered, plain_size) == 0);
    uasset_buffer_release(plain);
    uasset_buffer_release(filtered);

    /* Misaligned rules fail atomically. */
    uint8_t sentinel = 0x77U;
    uint8_t* bad_out = &sentinel;
    size_t bad_size = 11U;
    CHECK(uasset_package_encode_reflected_property_stream(package, &stream, rules, 3U, &bad_out,
                                                          &bad_size,
                                                          &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_out == &sentinel && bad_size == 11U && sentinel == 0x77U);
    uasset_package_release(package);
}

static void test_object_payload_compose(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    uint32_t i = 0U;
    static const char* const names[] = {
        "None",  "/Script/CoreUObject", "Package", "Class", "Object",
        "Asset", "IntProperty",         "Value"};
    for (uint32_t n = 0U; n < sizeof names / sizeof names[0]; ++n)
        CHECK(uasset_package_add_name(package, names[n], &i, NULL) == UASSET_OK && i == n);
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

    uasset_property_type_node type_node = {{6, 0}, 0};
    memset(&type_node, 0, sizeof type_node);
    type_node.name.index = 6;
    type_node.name.number = 0;
    type_node.inner_count = 0;
    uasset_property_tag_desc tag;
    memset(&tag, 0, sizeof tag);
    tag.struct_size = (uint32_t)sizeof tag;
    tag.name.index = 7;
    tag.name.number = 0;
    tag.type_nodes = &type_node;
    tag.type_node_count = 1U;
    tag.flags = 0U;
    const uint8_t value[4] = {0x2A, 0, 0, 0};
    uasset_property_stream_entry entry;
    memset(&entry, 0, sizeof entry);
    entry.tag = &tag;
    entry.value = value;
    entry.value_size = 4U;
    uasset_property_stream_desc stream;
    memset(&stream, 0, sizeof stream);
    stream.struct_size = (uint32_t)sizeof stream;
    stream.class_stream = 1U;
    stream.entries = &entry;
    stream.entry_count = 1U;

    const uint8_t prefix[2] = {0xAAU, 0xBBU};
    const uint8_t tail[3] = {0xDEU, 0xADU, 0xBEU};
    uasset_object_payload_compose_desc desc;
    memset(&desc, 0, sizeof desc);
    desc.struct_size = (uint32_t)sizeof desc;
    desc.has_script = 1U;
    desc.include_marker = 1U;
    desc.has_lazy_guid = 1U;
    desc.lazy_guid_words[0] = 0x11223344U;
    desc.lazy_guid_words[1] = 0x55667788U;
    desc.lazy_guid_words[2] = 0x99AABBCCU;
    desc.lazy_guid_words[3] = 0xDDEEFF00U;
    desc.prefix = prefix;
    desc.prefix_size = sizeof prefix;
    desc.stream = &stream;
    desc.tail = tail;
    desc.tail_size = sizeof tail;

    uint8_t* script = NULL;
    size_t script_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_package_encode_property_stream(package, &stream, &script, &script_size, &error) ==
          UASSET_OK);
    uint8_t* out = NULL;
    size_t out_size = 0U;
    CHECK(uasset_package_encode_object_payload(package, &desc, &out, &out_size, &error) ==
          UASSET_OK);
    wire_buf expected;
    memset(&expected, 0, sizeof expected);
    put_bytes(&expected, prefix, sizeof prefix);
    put_bytes(&expected, script, script_size);
    put_bool(&expected, 1);
    put_guid(&expected, 0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U);
    put_bytes(&expected, tail, sizeof tail);
    CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);

    /* The composed frame decodes through the public object payload reader. */
    CHECK(uasset_package_set_export_payload(package, 0U, out, out_size, (int64_t)sizeof prefix,
                                            (int64_t)(sizeof prefix + script_size),
                                            &error) == UASSET_OK);
    uasset_object_payload* payload = NULL;
    CHECK(uasset_package_decode_object_payload(package, 0U, &payload, &error) == UASSET_OK);
    uasset_object_payload_info info;
    memset(&info, 0, sizeof info);
    CHECK(uasset_object_payload_get_info(payload, &info, &error) == UASSET_OK);
    CHECK(info.prefix_offset == 0U && info.prefix_size == sizeof prefix &&
          info.script_offset == sizeof prefix && info.script_size == script_size &&
          info.marker_offset == sizeof prefix + script_size && info.marker_size == 20U &&
          info.native_tail_offset == sizeof prefix + script_size + 20U &&
          info.native_tail_size == sizeof tail && info.has_lazy_guid == 1U &&
          info.lazy_guid_words[0] == 0x11223344U);
    uasset_object_payload_release(payload);
    uasset_buffer_release(out);
    uasset_buffer_release(script);

    /* Exact UClass frame starts with the marker at byte zero. */
    uasset_object_payload_compose_desc marker_only;
    memset(&marker_only, 0, sizeof marker_only);
    marker_only.struct_size = (uint32_t)sizeof marker_only;
    marker_only.include_marker = 1U;
    CHECK(uasset_package_encode_object_payload(package, &marker_only, &out, &out_size, &error) ==
          UASSET_OK);
    const uint8_t zero_marker[4] = {0U, 0U, 0U, 0U};
    CHECK(out_size == 4U && memcmp(out, zero_marker, 4U) == 0);
    uasset_buffer_release(out);

    /* A nonzero exact prefix with marker but no script is refused. */
    marker_only.prefix = prefix;
    marker_only.prefix_size = sizeof prefix;
    uint8_t sentinel = 0x3CU;
    uint8_t* bad_out = &sentinel;
    size_t bad_size = 5U;
    CHECK(uasset_package_encode_object_payload(package, &marker_only, &bad_out, &bad_size,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_out == &sentinel && bad_size == 5U);
    uasset_package_release(package);
}

static void test_pin_link_editing(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    bp_format format = modern_format(0U, 1U);
    const uint32_t n_cat = blueprint_fixture_tag_name(&pkg, "Cat");
    const uint32_t n_sub = blueprint_fixture_tag_name(&pkg, "Sub");
    const uint32_t n_pin_name = blueprint_fixture_tag_name(&pkg, "PinName");
    const uint32_t n_node_asset = blueprint_fixture_tag_name(&pkg, "PinOwnerAsset");
    static const uint8_t dummy[1] = {0U};
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref, n_node_asset, dummy, 1U,
                                       0U, 0U) == 0);
    const int32_t owner_ref = 1; /* export index 0 -> package index 1 */
    const uint8_t ftext[] = {0U, 0U, 0U, 0U, 0xFFU, 0U, 0U, 0U, 0U};
    uasset_blueprint_pin_desc pins[2];
    pins[0] = pin_desc(owner_ref, 0x10U, 0U, 0U, 0U, n_pin_name, 1U, n_cat, n_sub);
    pins[1] = pin_desc(owner_ref, 0x20U, 0U, 0U, 0U, n_pin_name, 2U, n_cat, n_sub);
    for (uint32_t n = 0U; n < 2U; ++n) {
        pins[n].friendly_name = ftext;
        pins[n].friendly_name_size = sizeof ftext;
        pins[n].default_text_value = ftext;
        pins[n].default_text_value_size = sizeof ftext;
    }
    uasset_blueprint_pin_array_entry array_entries[2];
    memset(array_entries, 0, sizeof array_entries);
    array_entries[0].pin = &pins[0];
    array_entries[1].pin = &pins[1];
    uint8_t* pins_bytes = NULL;
    size_t pins_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_encode_pin_array(pkg.package, array_entries, 2U, &format, &pins_bytes,
                                            &pins_size, &error) == UASSET_OK);

    const uint8_t id_a[16] = {0x10U};
    const uint8_t id_b[16] = {0x20U};
    uasset_blueprint_link_update update;
    memset(&update, 0, sizeof update);
    memcpy(update.from_pin_id, id_a, 16U);
    update.from_owning_node = owner_ref;
    memcpy(update.to_pin_id, id_b, 16U);
    update.to_owning_node = owner_ref;
    uint8_t* edited = NULL;
    size_t edited_size = 0U;
    CHECK(uasset_blueprint_pin_array_edit_links(pkg.package, &format, pins_bytes, pins_size, NULL,
                                                0U, &update, 1U, NULL, 0U, &edited, &edited_size,
                                                &error) == UASSET_OK);
    uasset_blueprint_pin_list* list = NULL;
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_array(pkg.package, edited, edited_size, &format, &list,
                                            &consumed, &error) == UASSET_OK);
    CHECK(consumed == edited_size && uasset_blueprint_pin_list_count(list) == 2U);
    const uasset_blueprint_pin* pin_a = uasset_blueprint_pin_list_get(list, 0U);
    const uasset_blueprint_pin* pin_b = uasset_blueprint_pin_list_get(list, 1U);
    CHECK(pin_a != NULL && pin_b != NULL);
    CHECK(uasset_blueprint_pin_ref_list_count(pin_a->linked_to) == 1U);
    CHECK(uasset_blueprint_pin_ref_list_count(pin_b->linked_to) == 1U);
    uasset_blueprint_pin_ref link_a;
    uasset_blueprint_pin_ref link_b;
    memset(&link_a, 0, sizeof link_a);
    memset(&link_b, 0, sizeof link_b);
    CHECK(uasset_blueprint_pin_ref_list_get(pin_a->linked_to, 0U, &link_a, &error) == UASSET_OK);
    CHECK(uasset_blueprint_pin_ref_list_get(pin_b->linked_to, 0U, &link_b, &error) == UASSET_OK);
    CHECK(link_a.kind == UASSET_BLUEPRINT_PIN_REF_RECORD && link_a.owning_node == owner_ref &&
          link_a.pin_id[0] == id_b[0] && link_b.kind == UASSET_BLUEPRINT_PIN_REF_RECORD &&
          link_b.owning_node == owner_ref && link_b.pin_id[0] == id_a[0]);
    uasset_blueprint_pin_list_release(list);

    /* Remap pin A and update the stored reference in pin B. */
    const uint8_t id_c[16] = {0x30U};
    uasset_blueprint_link_identity remap;
    memset(&remap, 0, sizeof remap);
    memcpy(remap.old_pin_id, id_a, 16U);
    remap.old_owning_node = owner_ref;
    memcpy(remap.new_pin_id, id_c, 16U);
    remap.new_owning_node = owner_ref;
    uint8_t* remapped = NULL;
    size_t remapped_size = 0U;
    CHECK(uasset_blueprint_pin_array_edit_links(pkg.package, &format, edited, edited_size, NULL, 0U,
                                                NULL, 0U, &remap, 1U, &remapped, &remapped_size,
                                                &error) == UASSET_OK);
    list = NULL;
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_array(pkg.package, remapped, remapped_size, &format, &list,
                                            &consumed, &error) == UASSET_OK);
    pin_a = uasset_blueprint_pin_list_get(list, 0U);
    pin_b = uasset_blueprint_pin_list_get(list, 1U);
    CHECK(pin_a != NULL && pin_b != NULL && pin_a->pin_id[0] == id_c[0]);
    CHECK(uasset_blueprint_pin_ref_list_count(pin_b->linked_to) == 1U);
    memset(&link_b, 0, sizeof link_b);
    CHECK(uasset_blueprint_pin_ref_list_get(pin_b->linked_to, 0U, &link_b, &error) == UASSET_OK);
    CHECK(link_b.pin_id[0] == id_c[0]);
    uasset_blueprint_pin_list_release(list);
    uasset_buffer_release(remapped);

    /* Duplicate, dangling, self and cyclic updates are rejected atomically. */
    uint8_t sentinel = 0x4AU;
    uint8_t* bad_out = &sentinel;
    size_t bad_size = 29U;
    uasset_blueprint_link_update duplicates[2] = {update, update};
    CHECK(uasset_blueprint_pin_array_edit_links(pkg.package, &format, pins_bytes, pins_size, NULL,
                                                0U, duplicates, 2U, NULL, 0U, &bad_out, &bad_size,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_out == &sentinel && bad_size == 29U);
    uasset_blueprint_link_update dangling = update;
    dangling.to_pin_id[0] = 0x99U;
    CHECK(uasset_blueprint_pin_array_edit_links(pkg.package, &format, pins_bytes, pins_size, NULL,
                                                0U, &dangling, 1U, NULL, 0U, &bad_out, &bad_size,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_out == &sentinel && bad_size == 29U);
    uasset_blueprint_link_update self = update;
    memcpy(self.to_pin_id, id_a, 16U);
    CHECK(uasset_blueprint_pin_array_edit_links(pkg.package, &format, pins_bytes, pins_size, NULL,
                                                0U, &self, 1U, NULL, 0U, &bad_out, &bad_size,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_out == &sentinel && bad_size == 29U);
    uasset_blueprint_link_identity cycle[2];
    memset(cycle, 0, sizeof cycle);
    memcpy(cycle[0].old_pin_id, id_a, 16U);
    cycle[0].old_owning_node = owner_ref;
    memcpy(cycle[0].new_pin_id, id_b, 16U);
    cycle[0].new_owning_node = owner_ref;
    memcpy(cycle[1].old_pin_id, id_b, 16U);
    cycle[1].old_owning_node = owner_ref;
    memcpy(cycle[1].new_pin_id, id_a, 16U);
    cycle[1].new_owning_node = owner_ref;
    CHECK(uasset_blueprint_pin_array_edit_links(pkg.package, &format, pins_bytes, pins_size, NULL,
                                                0U, NULL, 0U, cycle, 2U, &bad_out, &bad_size,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_out == &sentinel && bad_size == 29U);
    const uint8_t truncated[3] = {0U, 0U, 0U};
    CHECK(uasset_blueprint_pin_array_edit_links(pkg.package, &format, truncated, sizeof truncated,
                                                NULL, 0U, NULL, 0U, NULL, 0U, &bad_out, &bad_size,
                                                &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(bad_out == &sentinel && bad_size == 29U);

    uasset_buffer_release(edited);
    uasset_buffer_release(pins_bytes);
    uasset_package_release(pkg.package);
}

static void test_blueprint_blocker_refusals(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    static const uint8_t dummy[1] = {0U};
    const uint32_t n_asset = blueprint_fixture_tag_name(&pkg, "BlockerAsset");
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref, n_asset, dummy, sizeof dummy,
                                       0U, 0U) == 0);

    uasset_error error;
    memset(&error, 0, sizeof error);
    /* Valid framed script block from 19.2 decodes and validates. */
    const uint8_t framed[15] = {7U,    0U,    0U,    0U,    7U, 0U, 0U, 0U,
                                0x25U, 0x04U, 0x1DU, 0x2AU, 0U, 0U, 0U};
    CHECK(uasset_blueprint_decode_kismet_opcodes(framed, sizeof framed, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    /* Truncated/mistyped framing is a validation failure, not a wall. */
    uint8_t bad_framed[15];
    memcpy(bad_framed, framed, sizeof framed);
    bad_framed[0] = 6U;
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_decode_kismet_opcodes(bad_framed, sizeof bad_framed, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY);
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_decode_kismet_opcodes(dummy, sizeof dummy, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_decode_kismet_opcodes(NULL, 0U, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(uasset_blueprint_decode_kismet_opcodes(NULL, 3U, NULL) == UASSET_ERROR_INVALID_ARGUMENT);

    /* Regeneration boundary is the external Blueprint compiler, not U-010. */
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_regenerate_kismet_bytecode(pkg.package, 0U, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION &&
          strstr(error.message, "U-010") == NULL &&
          strstr(error.message, "editor Blueprint compiler") != NULL);
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_decode_bgc_sparse_class_data(pkg.package, 0U, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION &&
          strstr(error.message, "resolved sparse struct schema") != NULL);
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_encode_bgc_sparse_class_data(pkg.package, 0U, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION &&
          strstr(error.message, "resolved sparse struct schema") != NULL);
    /* Invalid export indices are rejected before the specification blocker. */
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_regenerate_kismet_bytecode(pkg.package, 7U, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_blueprint_decode_bgc_sparse_class_data(pkg.package, 7U, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(pkg.package);
}

static void test_preservation_rewrite(void) {
    /* A Blueprint/graph payload with stored GUIDs must round-trip byte-identically
       through a generic package write/reopen with no semantic regeneration. */
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    bp_format format = modern_format(0U, 1U);
    const uint8_t ftext[] = {0U, 0U, 0U, 0U, 0xFFU, 0U, 0U, 0U, 0U};
    const uint32_t n_cat = blueprint_fixture_tag_name(&pkg, "Cat");
    const uint32_t n_sub = blueprint_fixture_tag_name(&pkg, "Sub");
    const uint32_t n_pin_name = blueprint_fixture_tag_name(&pkg, "PinName");
    const uint32_t n_node_asset = blueprint_fixture_tag_name(&pkg, "PreserveGraphAsset");
    const uint32_t n_field = blueprint_fixture_tag_name(&pkg, "SavedField");
    const uint32_t n_int = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const uint32_t n_graph = blueprint_fixture_tag_name(&pkg, "PreserveNode");
    static const uint8_t dummy[1] = {0U};
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_ref, n_node_asset, dummy,
                                       sizeof dummy, 0U, 0U) == 0);
    const int32_t owner_ref = 1;
    uasset_blueprint_pin_desc pin =
        pin_desc(owner_ref, 0x51U, 0U, 0U, 0U, n_pin_name, 1U, n_cat, n_sub);
    pin.friendly_name = ftext;
    pin.friendly_name_size = sizeof ftext;
    pin.default_text_value = ftext;
    pin.default_text_value_size = sizeof ftext;
    uasset_blueprint_pin_array_entry array_entry;
    memset(&array_entry, 0, sizeof array_entry);
    array_entry.pin = &pin;
    uint8_t* pins_bytes = NULL;
    size_t pins_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_encode_pin_array(pkg.package, &array_entry, 1U, &format, &pins_bytes,
                                            &pins_size, &error) == UASSET_OK);

    uasset_property_type_node type_node;
    memset(&type_node, 0, sizeof type_node);
    type_node.name.index = (int32_t)n_int;
    uasset_property_tag_desc tag;
    memset(&tag, 0, sizeof tag);
    tag.struct_size = (uint32_t)sizeof tag;
    tag.name.index = (int32_t)n_field;
    tag.type_nodes = &type_node;
    tag.type_node_count = 1U;
    const int32_t value = 123;
    uasset_blueprint_field_value field;
    memset(&field, 0, sizeof field);
    field.field_id = UASSET_BLUEPRINT_FIELD_UNKNOWN;
    field.tag = &tag;
    field.value = (const uint8_t*)&value;
    field.value_size = sizeof value;
    const uint32_t marker[4] = {1U, 2U, 3U, 4U};
    uint8_t* payload = NULL;
    size_t payload_size = 0U;
    CHECK(uasset_blueprint_encode_graph_payload(pkg.package, &format, &field, 1U, NULL, 0U,
                                                pins_bytes, pins_size, 1U, marker, &payload,
                                                &payload_size, &error) == UASSET_OK);
    /* Rebuild with unchanged script/pins and verify exact preservation. */
    const uint8_t* script = NULL;
    size_t script_size = 0U;
    {
        uasset_property_type_node tree[1];
        memset(tree, 0, sizeof tree);
        tree[0].name.index = (int32_t)n_int;
        uasset_property_stream_entry entry;
        memset(&entry, 0, sizeof entry);
        entry.tag = &tag;
        entry.value = (const uint8_t*)&value;
        entry.value_size = sizeof value;
        uasset_property_stream_desc stream;
        memset(&stream, 0, sizeof stream);
        stream.struct_size = (uint32_t)sizeof stream;
        stream.class_stream = 1U;
        stream.entries = &entry;
        stream.entry_count = 1U;
        uint8_t* script_alloc = NULL;
        size_t script_alloc_size = 0U;
        CHECK(uasset_package_encode_property_stream(pkg.package, &stream, &script_alloc,
                                                    &script_alloc_size, &error) == UASSET_OK);
        uint8_t* rebuilt = NULL;
        size_t rebuilt_size = 0U;
        CHECK(uasset_blueprint_rebuild_graph_payload(
                  pkg.package, 1U, marker, NULL, 0U, script_alloc, script_alloc_size, pins_bytes,
                  pins_size, NULL, 0U, &rebuilt, &rebuilt_size, &error) == UASSET_OK);
        CHECK(rebuilt_size == payload_size && memcmp(rebuilt, payload, payload_size) == 0);
        uasset_buffer_release(rebuilt);
        uasset_buffer_release(script_alloc);
        (void)script;
        (void)script_size;
    }
    const int node_index =
        blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref, n_graph, payload,
                                     payload_size, (int64_t)(payload_size - pins_size - 20U), 0U);
    CHECK(node_index == 1);
    uint8_t* package_bytes = NULL;
    size_t package_size = 0U;
    CHECK(uasset_package_write_memory(pkg.package, NULL, &package_bytes, &package_size, &error) ==
          UASSET_OK);
    uasset_package* reopened =
        uasset_package_open_memory(package_bytes, package_size, NULL, &error);
    CHECK(reopened != NULL);
    const uint8_t* reopened_payload = NULL;
    size_t reopened_size = 0U;
    CHECK(uasset_package_get_export_payload(reopened, 1U, &reopened_payload, &reopened_size,
                                            &error) == UASSET_OK);
    CHECK(reopened_size == payload_size && memcmp(reopened_payload, payload, payload_size) == 0);
    uasset_package_release(reopened);
    uasset_buffer_release(package_bytes);
    uasset_buffer_release(payload);
    uasset_buffer_release(pins_bytes);
    uasset_package_release(pkg.package);
}

static void test_native_object_wrapper(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t script_struct_ref =
        blueprint_fixture_add_object_import(&pkg, pkg.core_top_ref, "ScriptStruct");
    CHECK(script_struct_ref < 0);
    const uint32_t n_asset = blueprint_fixture_tag_name(&pkg, "NativeBlueprintObject");
    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_put_terminator(&payload);
    const size_t script_end = payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    blueprint_fixture_put_i32(&payload, 0); /* SuperStruct */
    blueprint_fixture_put_i32(&payload, 0); /* Children count */
    blueprint_fixture_put_i32(&payload, 0); /* PropertyCount */
    blueprint_fixture_put_i32(&payload, 0); /* ScriptBytecodeSize */
    blueprint_fixture_put_i32(&payload, 0); /* SerializedScriptSize */
    blueprint_fixture_put_u32(&payload, 0); /* StructFlags */
    CHECK(blueprint_fixture_add_export(&pkg, script_struct_ref, n_asset, payload.data, payload.size,
                                       (int64_t)script_end, 0U) == 0);
    uasset_native_object* native = NULL;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_package_decode_native_object(pkg.package, 0U, &native, &error) == UASSET_OK);
    uasset_native_object_info info;
    memset(&info, 0, sizeof info);
    CHECK(uasset_native_object_get_info(native, &info, &error) == UASSET_OK &&
          info.kind == UASSET_NATIVE_OBJECT_STRUCT);

    uasset_property_stream_desc empty_stream;
    memset(&empty_stream, 0, sizeof empty_stream);
    empty_stream.struct_size = (uint32_t)sizeof empty_stream;
    empty_stream.class_stream = 1U;
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_blueprint_encode_native_object_payload(pkg.package, native, &empty_stream, NULL,
                                                        0U, &encoded, &encoded_size,
                                                        &error) == UASSET_OK);
    CHECK(encoded_size == payload.size && memcmp(encoded, payload.data, payload.size) == 0);
    uasset_buffer_release(encoded);

    const uint32_t n_field = blueprint_fixture_tag_name(&pkg, "ReflectedValue");
    const uint32_t n_int = blueprint_fixture_tag_name(&pkg, "IntProperty");
    uasset_property_type_node type_node;
    memset(&type_node, 0, sizeof type_node);
    type_node.name.index = (int32_t)n_int;
    uasset_property_tag_desc tag;
    memset(&tag, 0, sizeof tag);
    tag.struct_size = (uint32_t)sizeof tag;
    tag.name.index = (int32_t)n_field;
    tag.type_nodes = &type_node;
    tag.type_node_count = 1U;
    const int32_t value = 42;
    uasset_property_stream_entry entry;
    memset(&entry, 0, sizeof entry);
    entry.tag = &tag;
    entry.value = (const uint8_t*)&value;
    entry.value_size = sizeof value;
    uasset_property_stream_desc stream = empty_stream;
    stream.entries = &entry;
    stream.entry_count = 1U;
    uint8_t* script = NULL;
    size_t script_size = 0U;
    CHECK(uasset_package_encode_property_stream(pkg.package, &stream, &script, &script_size,
                                                &error) == UASSET_OK);
    encoded = NULL;
    encoded_size = 0U;
    CHECK(uasset_blueprint_encode_native_object_payload(pkg.package, native, &stream, NULL, 0U,
                                                        &encoded, &encoded_size,
                                                        &error) == UASSET_OK);
    CHECK(encoded_size == payload.size - script_end + script_size);
    CHECK(uasset_package_set_export_payload(pkg.package, 0U, encoded, encoded_size, 0,
                                            (int64_t)script_size, &error) == UASSET_OK);
    uasset_native_object* decoded_native = NULL;
    CHECK(uasset_package_decode_native_object(pkg.package, 0U, &decoded_native, &error) ==
          UASSET_OK);
    const uint8_t* decoded_script = NULL;
    size_t decoded_script_size = 0U;
    CHECK(uasset_native_object_get_script_stream(decoded_native, &decoded_script,
                                                 &decoded_script_size, &error) == UASSET_OK);
    CHECK(decoded_script_size == script_size && memcmp(decoded_script, script, script_size) == 0);
    uasset_native_object_release(decoded_native);
    uasset_buffer_release(encoded);
    uasset_buffer_release(script);
    uasset_native_object_release(native);
    uasset_package_release(pkg.package);
}

static void test_big_endian_pin_vector(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    uint32_t i = 0U;
    static const char* const names[] = {
        "None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset", "PinName", "Cat",
        "Sub"};
    for (uint32_t n = 0U; n < sizeof names / sizeof names[0]; ++n)
        CHECK(uasset_package_add_name(package, names[n], &i, NULL) == UASSET_OK && i == n);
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
    CHECK(uasset_package_add_export(package, &exp, dummy, sizeof dummy, &i, NULL) == UASSET_OK);

    const uint8_t ftext[] = {0U, 0U, 0U, 0U, 0xFFU};
    bp_format format = modern_format(1U, 1U);
    uasset_blueprint_pin_desc pin = pin_desc(-1, 0x11U, 0U, 0U, 0U, 6U, 1U, 7U, 8U);
    pin.friendly_name = ftext;
    pin.friendly_name_size = sizeof ftext;
    pin.default_text_value = ftext;
    pin.default_text_value_size = sizeof ftext;
    uasset_blueprint_pin_array_entry entry;
    memset(&entry, 0, sizeof entry);
    entry.pin = &pin;
    uint8_t* out = NULL;
    size_t out_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_encode_pin_array(package, &entry, 1U, &format, &out, &out_size,
                                            &error) == UASSET_OK);
    wire_buf expected;
    memset(&expected, 0, sizeof expected);
    expected.swapped = 1U;
    put_i32(&expected, 1);
    put_bool(&expected, 0);
    put_i32(&expected, -1);
    put_guid(&expected, 0x11U, 0U, 0U, 0U);
    expected_pin(&expected, -1, 0x11U, 0U, 0U, 0U, 6U, 1, 1U, 7U, 8U, "Tip", "Default", "Auto",
                 0xB1U, 0U, 1U);
    CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);
    uasset_buffer_release(out);
    uasset_package_release(package);
}

int main(void) {
    test_big_endian_pin_vector();
    test_native_object_wrapper();
    test_reflected_property_set();
    test_object_payload_compose();
    test_pin_link_editing();
    test_blueprint_blocker_refusals();
    test_preservation_rewrite();
    return GFailures == 0 ? 0 : 1;
}
