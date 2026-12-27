// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include "support/blueprint/blueprint_fixture.h"

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "%d: %s\n", __LINE__, #expression);                                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static int string_is(uasset_string* value, const char* expected) {
    const int equal = value->data != NULL && value->length == strlen(expected) &&
                      memcmp(value->data, expected, value->length) == 0;
    uasset_string_release(value);
    return equal;
}

static int guid_is(const uint8_t actual[16], uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    const uint32_t words[4] = {a, b, c, d};
    for (size_t i = 0; i < 4U; ++i) {
        for (size_t j = 0; j < 4U; ++j) {
            if (actual[i * 4U + j] != (uint8_t)(words[i] >> (8U * j))) {
                return 0;
            }
        }
    }
    return 1;
}

static uasset_blueprint_format make_format(int32_t blueprints) {
    uasset_blueprint_format format = {0};
    format.struct_size = (uint32_t)sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = blueprints;
    format.framework_object_version = 31;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

static void test_graph_and_node_reflected(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const uint32_t n_schema = blueprint_fixture_tag_name(&pkg, "Schema");
    const uint32_t n_nodes = blueprint_fixture_tag_name(&pkg, "Nodes");
    const uint32_t n_editable = blueprint_fixture_tag_name(&pkg, "bEditable");
    const uint32_t n_deletion = blueprint_fixture_tag_name(&pkg, "bAllowDeletion");
    const uint32_t n_renaming = blueprint_fixture_tag_name(&pkg, "bAllowRenaming");
    const uint32_t n_subgraphs = blueprint_fixture_tag_name(&pkg, "SubGraphs");
    const uint32_t n_graph_guid = blueprint_fixture_tag_name(&pkg, "GraphGuid");
    const uint32_t n_interface_guid = blueprint_fixture_tag_name(&pkg, "InterfaceGuid");
    const uint32_t n_unknown = blueprint_fixture_tag_name(&pkg, "ExtraGraphData");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_bool_property = blueprint_fixture_tag_name(&pkg, "BoolProperty");
    const uint32_t n_int_property = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(&pkg, "Guid");
    const uint32_t n_str_property = blueprint_fixture_tag_name(&pkg, "StrProperty");
    const uint32_t n_byte_property = blueprint_fixture_tag_name(&pkg, "ByteProperty");
    const uint32_t n_pos_x = blueprint_fixture_tag_name(&pkg, "NodePosX");
    const uint32_t n_pos_y = blueprint_fixture_tag_name(&pkg, "NodePosY");
    const uint32_t n_width = blueprint_fixture_tag_name(&pkg, "NodeWidth");
    const uint32_t n_height = blueprint_fixture_tag_name(&pkg, "NodeHeight");
    const uint32_t n_advanced = blueprint_fixture_tag_name(&pkg, "AdvancedPinDisplay");
    const uint32_t n_enabled = blueprint_fixture_tag_name(&pkg, "EnabledState");
    const uint32_t n_comment = blueprint_fixture_tag_name(&pkg, "NodeComment");
    const uint32_t n_error_type = blueprint_fixture_tag_name(&pkg, "ErrorType");
    const uint32_t n_error_msg = blueprint_fixture_tag_name(&pkg, "ErrorMsg");
    const uint32_t n_node_guid = blueprint_fixture_tag_name(&pkg, "NodeGuid");

    blueprint_fixture_buf payload = {0};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_i32(&value, pkg.obj_ed_graph_schema_ref);
    blueprint_fixture_put_tag_simple(&payload, n_schema, n_object_property, 0U, value.data,
                                     value.size);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_i32(&value, pkg.class_ed_graph_node_ref);
    blueprint_fixture_put_i32(&value, 0);
    {
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&payload, n_nodes, nodes, 2U, 0U, NULL, value.data, value.size);
    }
    blueprint_fixture_put_tag_simple(&payload, n_editable, n_bool_property, 0x10U, NULL, 0U);
    blueprint_fixture_put_tag_simple(&payload, n_deletion, n_bool_property, 0U, NULL, 0U);
    blueprint_fixture_put_tag_simple(&payload, n_renaming, n_bool_property, 0x10U, NULL, 0U);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_i32(&value, pkg.class_ed_graph_ref);
    {
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&payload, n_subgraphs, nodes, 2U, 0U, NULL, value.data,
                                  value.size);
    }

    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0x55U, 0x66U, 0x77U, 0x88U);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_graph_guid, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0x99U, 0xAAU, 0xBBU, 0xCCU);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_interface_guid, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 9);
    blueprint_fixture_put_tag_simple(&payload, n_unknown, n_int_property, 0U, value.data,
                                     value.size);
    blueprint_fixture_put_terminator(&payload);
    const int64_t graph_script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_ref,
                                       blueprint_fixture_tag_name(&pkg, "GraphAsset"), payload.data,
                                       payload.size, graph_script_end, 0U) == 0);

    /* Node export payload: reflected node fields, lazy marker, then Pins. */
    blueprint_fixture_buf node_payload = {0};
    blueprint_fixture_put_u8(&node_payload, 0U);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, -120);
    blueprint_fixture_put_tag_simple(&node_payload, n_pos_x, n_int_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 45);
    blueprint_fixture_put_tag_simple(&node_payload, n_pos_y, n_int_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 200);
    blueprint_fixture_put_tag_simple(&node_payload, n_width, n_int_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 80);
    blueprint_fixture_put_tag_simple(&node_payload, n_height, n_int_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_u8(&value, 1U);
    blueprint_fixture_put_tag_simple(&node_payload, n_advanced, n_byte_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_u8(&value, 2U);
    blueprint_fixture_put_tag_simple(&node_payload, n_enabled, n_byte_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "Node Comment");
    blueprint_fixture_put_tag_simple(&node_payload, n_comment, n_str_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 3);
    blueprint_fixture_put_tag_simple(&node_payload, n_error_type, n_int_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "Error Text");
    blueprint_fixture_put_tag_simple(&node_payload, n_error_msg, n_str_property, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0xDEU, 0xADU, 0xBEU, 0xEFU);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg.n_core, 0}};
        blueprint_fixture_put_tag(&node_payload, n_node_guid, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    blueprint_fixture_put_terminator(&node_payload);
    const int64_t node_script_end = (int64_t)node_payload.size;
    blueprint_fixture_put_bool32(&node_payload, 0);

    const uint32_t n_pin_name = blueprint_fixture_tag_name(&pkg, "PinNameValue");
    const uint32_t n_pin_category = blueprint_fixture_tag_name(&pkg, "PinCategory");
    const uint32_t n_pin_sub_category = blueprint_fixture_tag_name(&pkg, "PinSubCategory");
    const uint32_t n_member = blueprint_fixture_tag_name(&pkg, "MemberName");
    blueprint_fixture_buf pins = {0};
    blueprint_fixture_put_i32(&pins, 2);
    blueprint_fixture_put_bool32(&pins, 1);
    blueprint_fixture_put_bool32(&pins, 0);
    const int32_t owning_node_ref = 2; /* export index 1 */
    blueprint_fixture_put_i32(&pins, owning_node_ref);
    blueprint_fixture_put_guid(&pins, 0x21U, 0x22U, 0x23U, 0x24U);
    blueprint_fixture_put_i32(&pins, owning_node_ref);
    blueprint_fixture_put_guid(&pins, 0x21U, 0x22U, 0x23U, 0x24U);
    blueprint_fixture_put_name(&pins, n_pin_name);
    blueprint_fixture_put_ftext_none(&pins, NULL);
    blueprint_fixture_put_i32(&pins, 5);
    blueprint_fixture_put_fstring(&pins, "Tip");
    blueprint_fixture_put_u8(&pins, 1U);
    blueprint_fixture_put_name(&pins, n_pin_category);
    blueprint_fixture_put_name(&pins, n_pin_sub_category);
    blueprint_fixture_put_i32(&pins, 0);
    blueprint_fixture_put_u8(&pins, 0U);
    blueprint_fixture_put_bool32(&pins, 0);
    blueprint_fixture_put_bool32(&pins, 0);
    blueprint_fixture_put_i32(&pins, 0);
    blueprint_fixture_put_name(&pins, n_member);
    blueprint_fixture_put_guid(&pins, 1U, 2U, 3U, 4U);
    blueprint_fixture_put_bool32(&pins, 0);
    blueprint_fixture_put_bool32(&pins, 0);
    blueprint_fixture_put_bool32(&pins, 0);
    blueprint_fixture_put_fstring(&pins, "Default");
    blueprint_fixture_put_fstring(&pins, "Auto");
    blueprint_fixture_put_i32(&pins, 0);
    blueprint_fixture_put_ftext_none(&pins, NULL);
    blueprint_fixture_put_i32(&pins, 0);
    blueprint_fixture_put_i32(&pins, 0);
    blueprint_fixture_put_bool32(&pins, 1);
    blueprint_fixture_put_bool32(&pins, 1);
    blueprint_fixture_put_guid(&pins, 0x91U, 0x92U, 0x93U, 0x94U);
    blueprint_fixture_put_u32(&pins, 0xA5U);
    const uint64_t expected_pins_offset = (uint64_t)node_payload.size;
    blueprint_fixture_put_bytes(&node_payload, pins.data, pins.size);
    const size_t node_payload_size = node_payload.size;
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_ed_graph_node_ref, blueprint_fixture_tag_name(&pkg, "NodeAsset"),
              node_payload.data, node_payload_size, node_script_end, 0U) == 1);

    uasset_blueprint_format format = make_format(10);
    uasset_error error = {0};
    uasset_blueprint_graph* graph = NULL;
    CHECK(uasset_blueprint_decode_graph(pkg.package, 0U, &format, &graph, &error) == UASSET_OK);
    uasset_blueprint_graph_info ginfo;
    memset(&ginfo, 0, sizeof(ginfo));
    CHECK(uasset_blueprint_graph_get_info(graph, &ginfo, &error) == UASSET_OK);
    CHECK(ginfo.kind == UASSET_BLUEPRINT_GRAPH_ED_GRAPH);
    CHECK(ginfo.has_schema == 1U && ginfo.schema_ref == pkg.obj_ed_graph_schema_ref);
    CHECK(ginfo.node_ref_count == 2U && ginfo.subgraph_ref_count == 1U);
    CHECK(ginfo.has_editable == 1U && ginfo.editable == 1U && ginfo.has_allow_deletion == 1U &&
          ginfo.allow_deletion == 0U && ginfo.has_allow_renaming == 1U &&
          ginfo.allow_renaming == 1U);
    CHECK(ginfo.has_graph_guid == 1U && guid_is(ginfo.graph_guid, 0x55U, 0x66U, 0x77U, 0x88U));
    CHECK(ginfo.has_interface_guid == 1U &&
          guid_is(ginfo.interface_guid, 0x99U, 0xAAU, 0xBBU, 0xCCU));
    CHECK(ginfo.unknown_field_count == 1U && ginfo.has_lazy_guid_marker == 1U &&
          ginfo.trailing_size == 0U);
    uint32_t count = 0U;
    CHECK(uasset_blueprint_graph_ref_array_count(graph, UASSET_BLUEPRINT_FIELD_NODES, &count,
                                                 &error) == UASSET_OK &&
          count == 2U);
    int32_t ref = 0;
    CHECK(uasset_blueprint_graph_ref_array_get(graph, UASSET_BLUEPRINT_FIELD_NODES, 0U, &ref,
                                               &error) == UASSET_OK &&
          ref == pkg.class_ed_graph_node_ref);
    uasset_string text = {0};
    CHECK(uasset_blueprint_graph_get_class_path(graph, &text, &error) == UASSET_OK);
    CHECK(string_is(&text, "/Script/Engine.EdGraph"));
    const uint8_t* raw_stream = NULL;
    size_t raw_stream_size = 0U;
    CHECK(uasset_blueprint_graph_get_raw_stream(graph, &raw_stream, &raw_stream_size, &error) ==
              UASSET_OK &&
          raw_stream != NULL && raw_stream_size > 8U);
    uasset_blueprint_graph_release(graph);

    graph = NULL;
    CHECK(uasset_blueprint_decode_graph(pkg.package, 1U, &format, &graph, &error) == UASSET_OK);
    CHECK(uasset_blueprint_graph_get_info(graph, &ginfo, &error) == UASSET_OK);
    CHECK(ginfo.kind == UASSET_BLUEPRINT_GRAPH_ED_GRAPH_NODE);
    CHECK(ginfo.has_node_pos_x == 1U && ginfo.node_pos_x == -120);
    CHECK(ginfo.has_node_pos_y == 1U && ginfo.node_pos_y == 45);
    CHECK(ginfo.has_node_width == 1U && ginfo.node_width == 200);
    CHECK(ginfo.has_node_height == 1U && ginfo.node_height == 80);
    CHECK(ginfo.has_advanced_pin_display == 1U && ginfo.advanced_pin_display == 1U);
    CHECK(ginfo.has_enabled_state == 1U && ginfo.enabled_state == 2U);
    CHECK(ginfo.has_error_type == 1U && ginfo.error_type == 3);
    CHECK(ginfo.has_node_guid == 1U && guid_is(ginfo.node_guid, 0xDEU, 0xADU, 0xBEU, 0xEFU));
    CHECK(uasset_blueprint_graph_get_string(graph, UASSET_BLUEPRINT_FIELD_NODE_COMMENT, &text,
                                            &error) == UASSET_OK &&
          string_is(&text, "Node Comment"));
    CHECK(uasset_blueprint_graph_get_string(graph, UASSET_BLUEPRINT_FIELD_ERROR_MSG, &text,
                                            &error) == UASSET_OK &&
          string_is(&text, "Error Text"));
    uasset_blueprint_graph_release(graph);

    uasset_blueprint_pin_list* list = NULL;
    uint64_t pins_offset = 0U;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 1U, &format, &list, &pins_offset,
                                                 &error) == UASSET_OK);
    CHECK(list != NULL && pins_offset == expected_pins_offset);
    CHECK(uasset_blueprint_pin_list_count(list) == 2U);
    const uasset_blueprint_pin* null_pin = uasset_blueprint_pin_list_get(list, 0U);
    const uasset_blueprint_pin* real_pin = uasset_blueprint_pin_list_get(list, 1U);
    CHECK(null_pin != NULL && null_pin->is_null == 1U);
    CHECK(real_pin != NULL && real_pin->is_null == 0U && real_pin->owning_node == owning_node_ref &&
          guid_is(real_pin->pin_id, 0x21U, 0x22U, 0x23U, 0x24U));
    CHECK(real_pin->has_friendly_name == 1U && real_pin->has_source_index == 1U &&
          real_pin->source_index == 5);
    CHECK(real_pin->has_flags == 1U && real_pin->flags == 0xA5U && real_pin->is_hidden == 1U &&
          real_pin->is_not_connectable == 0U && real_pin->is_default_value_read_only == 1U &&
          real_pin->is_default_value_ignored == 0U && real_pin->is_advanced_view == 0U &&
          real_pin->is_orphaned_pin == 1U && real_pin->has_snapped_child == 0U &&
          real_pin->has_snapped_parent == 1U);
    uasset_blueprint_pin_list_release(list);

    list = NULL;
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_node_pins_explicit(pkg.package, 1U, expected_pins_offset, &format,
                                                     &list, &consumed, &error) == UASSET_OK);
    CHECK(list != NULL && consumed == node_payload_size - (size_t)expected_pins_offset);
    uasset_blueprint_pin_list_release(list);

    uasset_blueprint_format old_format = make_format(3);
    list = NULL;
    consumed = 777U;
    CHECK(uasset_blueprint_decode_node_pins_explicit(pkg.package, 1U, expected_pins_offset,
                                                     &old_format, &list, &consumed,
                                                     &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(list == NULL && consumed == 777U);
    uasset_blueprint_pin_list* unchanged = (uasset_blueprint_pin_list*)(uintptr_t)0x55U;
    uasset_blueprint_pin_list* sentinel = unchanged;
    pins_offset = 999U;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 1U, &old_format, &unchanged,
                                                 &pins_offset,
                                                 &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel && pins_offset == 999U);

    /* Exact-frame refusal: one extra byte after a complete Pins array. */
    blueprint_fixture_buf extra_payload = {0};
    blueprint_fixture_put_u8(&extra_payload, 0U);
    blueprint_fixture_put_terminator(&extra_payload);
    const int64_t extra_script_end = (int64_t)extra_payload.size;
    blueprint_fixture_put_bool32(&extra_payload, 0);
    blueprint_fixture_put_i32(&extra_payload, 1);
    blueprint_fixture_put_bool32(&extra_payload, 1);
    blueprint_fixture_put_u8(&extra_payload, 0xCCU);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_ed_graph_node_ref, blueprint_fixture_tag_name(&pkg, "NodeExtra"),
              extra_payload.data, extra_payload.size, extra_script_end, 0U) == 2);
    unchanged = sentinel;
    pins_offset = 999U;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 2U, &format, &unchanged, &pins_offset,
                                                 &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel && pins_offset == 999U);

    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_graph_and_node_reflected();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
