// SPDX-License-Identifier: MPL-2.0

#include "support/blueprint/blueprint_fixture.h"
#include "support/blueprint/blueprint_write_fixture.h"
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

static void test_graph_payload_builder(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    bp_format format = modern_format(0U, 1U);
    const uint32_t n_schema = blueprint_fixture_tag_name(&pkg, "Schema");
    const uint32_t n_nodes = blueprint_fixture_tag_name(&pkg, "Nodes");
    const uint32_t n_editable = blueprint_fixture_tag_name(&pkg, "bEditable");
    const uint32_t n_unknown = blueprint_fixture_tag_name(&pkg, "ExtraGraphData");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_bool_property = blueprint_fixture_tag_name(&pkg, "BoolProperty");
    const uint32_t n_int_property = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const uint32_t n_graph_asset = blueprint_fixture_tag_name(&pkg, "GraphAsset");

    uasset_property_type_node object_type[1];
    memset(object_type, 0, sizeof object_type);
    object_type[0].name.index = (int32_t)n_object_property;
    uasset_property_type_node bool_type[1];
    memset(bool_type, 0, sizeof bool_type);
    bool_type[0].name.index = (int32_t)n_bool_property;
    uasset_property_type_node int_type[1];
    memset(int_type, 0, sizeof int_type);
    int_type[0].name.index = (int32_t)n_int_property;
    uasset_property_type_node nodes_type[2];
    memset(nodes_type, 0, sizeof nodes_type);
    nodes_type[0].name.index = (int32_t)n_array_property;
    nodes_type[0].inner_count = 1;
    nodes_type[1].name.index = (int32_t)n_object_property;

    const int32_t schema_value = pkg.obj_ed_graph_schema_ref;
    uint8_t nodes_value[8];
    memset(nodes_value, 0, sizeof nodes_value);
    nodes_value[0] = 1U; /* count 1, null node ref */
    const int32_t unknown_value = 9;
    uasset_property_tag_desc tags[4];
    memset(tags, 0, sizeof tags);
    for (uint32_t n = 0U; n < 4U; ++n)
        tags[n].struct_size = (uint32_t)sizeof tags[n];
    tags[0].name.index = (int32_t)n_schema;
    tags[0].type_nodes = object_type;
    tags[0].type_node_count = 1U;
    tags[1].name.index = (int32_t)n_nodes;
    tags[1].type_nodes = nodes_type;
    tags[1].type_node_count = 2U;
    tags[2].name.index = (int32_t)n_editable;
    tags[2].type_nodes = bool_type;
    tags[2].type_node_count = 1U;
    tags[2].bool_true = 1U;
    tags[3].name.index = (int32_t)n_unknown;
    tags[3].type_nodes = int_type;
    tags[3].type_node_count = 1U;

    uasset_blueprint_field_value fields[4];
    memset(fields, 0, sizeof fields);
    fields[0].field_id = UASSET_BLUEPRINT_FIELD_SCHEMA;
    fields[0].tag = &tags[0];
    fields[0].value = (const uint8_t*)&schema_value;
    fields[0].value_size = sizeof schema_value;
    fields[1].field_id = UASSET_BLUEPRINT_FIELD_NODES;
    fields[1].tag = &tags[1];
    fields[1].value = nodes_value;
    fields[1].value_size = sizeof nodes_value;
    fields[2].field_id = UASSET_BLUEPRINT_FIELD_B_EDITABLE;
    fields[2].tag = &tags[2];
    fields[3].field_id = UASSET_BLUEPRINT_FIELD_UNKNOWN;
    fields[3].tag = &tags[3];
    fields[3].value = (const uint8_t*)&unknown_value;
    fields[3].value_size = sizeof unknown_value;

    const uint32_t marker_words[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    uint8_t* out = NULL;
    size_t out_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_encode_graph_payload(pkg.package, &format, fields, 4U, NULL, 0U, NULL,
                                                0U, 1U, marker_words, &out, &out_size,
                                                &error) == UASSET_OK);
    blueprint_fixture_buf expected = {0};
    blueprint_fixture_put_u8(&expected, 0U);
    {
        const blueprint_fixture_type_node types[] = {{n_object_property, 0}};
        blueprint_fixture_put_tag(&expected, n_schema, types, 1U, 0U, NULL,
                                  (const uint8_t*)&schema_value, sizeof schema_value);
    }
    {
        const blueprint_fixture_type_node types[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&expected, n_nodes, types, 2U, 0U, NULL, nodes_value,
                                  sizeof nodes_value);
    }
    blueprint_fixture_add_bool_tag(&expected, n_editable, n_bool_property, 1);
    {
        const blueprint_fixture_type_node types[] = {{n_int_property, 0}};
        blueprint_fixture_put_tag(&expected, n_unknown, types, 1U, 0U, NULL,
                                  (const uint8_t*)&unknown_value, sizeof unknown_value);
    }
    blueprint_fixture_put_terminator(&expected);
    const size_t script_end = expected.size;
    blueprint_fixture_put_bool32(&expected, 1);
    blueprint_fixture_put_guid(&expected, marker_words[0], marker_words[1], marker_words[2],
                               marker_words[3]);
    CHECK(out_size == expected.size && memcmp(out, expected.data, expected.size) == 0);

    const int export_index =
        blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_ref, n_graph_asset, expected.data,
                                     expected.size, (int64_t)script_end, 0U);
    CHECK(export_index >= 0);
    uasset_blueprint_graph* graph = NULL;
    CHECK(uasset_blueprint_decode_graph(pkg.package, (uint32_t)export_index, &format, &graph,
                                        &error) == UASSET_OK);
    uasset_blueprint_graph_info info;
    memset(&info, 0, sizeof info);
    CHECK(uasset_blueprint_graph_get_info(graph, &info, &error) == UASSET_OK);
    CHECK(info.kind == UASSET_BLUEPRINT_GRAPH_ED_GRAPH && info.schema_ref == schema_value &&
          info.has_editable != 0U && info.editable == 1U && info.node_ref_count == 1U &&
          info.unknown_field_count == 1U && info.has_lazy_guid != 0U);
    uasset_blueprint_graph_release(graph);
    uasset_buffer_release(out);

    uasset_blueprint_field_value duplicate[2] = {fields[0], fields[0]};
    uint8_t sentinel = 0x6BU;
    uint8_t* bad_out = &sentinel;
    size_t bad_size = 17U;
    CHECK(uasset_blueprint_encode_graph_payload(pkg.package, &format, duplicate, 2U, NULL, 0U, NULL,
                                                0U, 1U, marker_words, &bad_out, &bad_size,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_out == &sentinel && bad_size == 17U);
    uasset_package_release(pkg.package);
}

static void test_graph_big_endian_pins(void) {
    /* Independent big-endian pin array vector using only public format gates:
       pin/type/ref/array encoders do not depend on package byte order. */
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    uint32_t index = 0U;
    static const char* const names[] = {
        "None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset", "PinName", "Cat",
        "Sub"};
    for (uint32_t n = 0U; n < sizeof names / sizeof names[0]; ++n)
        CHECK(uasset_package_add_name(package, names[n], &index, NULL) == UASSET_OK && index == n);
    uasset_import_info imp;
    memset(&imp, 0, sizeof imp);
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(package, &imp, &index, NULL) == UASSET_OK && index == 0U);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(package, &imp, &index, NULL) == UASSET_OK && index == 1U);
    static const uint8_t dummy[1] = {0U};
    uasset_export_info exp;
    memset(&exp, 0, sizeof exp);
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package, &exp, dummy, sizeof dummy, &index, NULL) == UASSET_OK);

    const uint8_t ftext[] = {0U, 0U, 0U, 0U, 0xFFU};
    bp_format format = modern_format(1U, 1U);
    uasset_blueprint_pin_desc pin = pin_desc(-1, 0x11U, 0U, 0U, 0U, 6U, 1U, 7U, 8U);
    pin.friendly_name = ftext;
    pin.friendly_name_size = sizeof ftext;
    pin.default_text_value = ftext;
    pin.default_text_value_size = sizeof ftext;
    uasset_blueprint_pin_ref linked;
    memset(&linked, 0, sizeof linked);
    linked.struct_size = (uint32_t)sizeof linked;
    linked.kind = UASSET_BLUEPRINT_PIN_REF_RECORD;
    linked.owning_node = -1;
    linked.pin_id[0] = 0xA1U;
    linked.pin_id[4] = 0xA2U;
    linked.pin_id[8] = 0xA3U;
    linked.pin_id[12] = 0xA4U;
    pin.linked_to = &linked;
    pin.linked_to_count = 1U;
    uasset_blueprint_pin_array_entry entry;
    memset(&entry, 0, sizeof entry);
    entry.pin = &pin;
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof error);
    CHECK(uasset_blueprint_encode_pin_array(package, &entry, 1U, &format, &encoded, &encoded_size,
                                            &error) == UASSET_OK);
    wire_buf expected;
    memset(&expected, 0, sizeof expected);
    expected.swapped = 1U;
    put_i32(&expected, 1);
    put_bool(&expected, 0);
    put_i32(&expected, -1);
    put_guid(&expected, 0x11U, 0U, 0U, 0U);
    expected_pin(&expected, -1, 0x11U, 0U, 0U, 0U, 6U, 1, 1U, 7U, 8U, "Tip", "Default", "Auto",
                 0xB1U, 1U, 1U);
    CHECK(encoded_size == expected.size && memcmp(encoded, expected.data, expected.size) == 0);
    uasset_buffer_release(encoded);

    /* DefaultTextValue FText record is required by the pin encoder contract. */
    uasset_blueprint_pin_desc missing_text = pin;
    missing_text.default_text_value = NULL;
    missing_text.default_text_value_size = 0U;
    uasset_blueprint_pin_array_entry text_entry;
    memset(&text_entry, 0, sizeof text_entry);
    text_entry.pin = &missing_text;
    uint8_t sentinel = 0x5AU;
    uint8_t* bad_out = &sentinel;
    size_t bad_size = 11U;
    CHECK(uasset_blueprint_encode_pin_array(package, &text_entry, 1U, &format, &bad_out, &bad_size,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_out == &sentinel && bad_size == 11U);
    uasset_package_release(package);
}

int main(void) {
    test_graph_payload_builder();
    test_graph_big_endian_pins();
    return GFailures == 0 ? 0 : 1;
}
