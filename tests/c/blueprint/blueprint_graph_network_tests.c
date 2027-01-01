// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_graph_semantic.h>

#include "support/blueprint/blueprint_fixture.h"
#include "support/blueprint/blueprint_graph_fixture.h"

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

static uasset_blueprint_format make_format(void) {
    uasset_blueprint_format format;
    memset(&format, 0, sizeof(format));
    format.struct_size = (uint32_t)sizeof(format);
    format.file_version_ue4 = 522;
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

static int32_t add_native_class(blueprint_fixture_pkg* pkg, const char* class_name,
                                const char* module) {
    const uint32_t n_module = blueprint_fixture_add_name(pkg->package, module);
    const uint32_t n_class = blueprint_fixture_add_name(pkg->package, class_name);
    const int32_t module_top =
        blueprint_fixture_add_import(pkg->package, pkg->n_core, pkg->n_package, n_module, 0);
    CHECK(module_top < 0);
    return blueprint_fixture_add_import(pkg->package, pkg->n_core, pkg->n_class, n_class,
                                        module_top);
}

static int add_node_export(blueprint_fixture_pkg* pkg, int32_t class_ref, const char* name,
                           uint32_t guid_a, const blueprint_graph_pin* pins, size_t pin_count) {
    const uint32_t n_guid_name = blueprint_fixture_tag_name(pkg, "NodeGuid");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(pkg, "StructProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(pkg, "Guid");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value;
    memset(&value, 0, sizeof(value));
    blueprint_fixture_put_guid(&value, guid_a, 0xADU, 0xBEU, 0xEFU);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg->n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_guid_name, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    blueprint_graph_put_pin_array(pkg, &payload, pins, pin_count);
    return blueprint_fixture_add_export(pkg, class_ref, blueprint_fixture_tag_name(pkg, name),
                                        payload.data, payload.size, script_end, 0U);
}

/* mode: 0 = absent Nodes tag, 1 = present Nodes tag. refs are local export indices. */
static int add_graph_export(blueprint_fixture_pkg* pkg, const char* name, const uint32_t* refs,
                            size_t ref_count, int mode) {
    const uint32_t n_nodes = blueprint_fixture_tag_name(pkg, "Nodes");
    const uint32_t n_array_property = blueprint_fixture_tag_name(pkg, "ArrayProperty");
    const uint32_t n_object_property = blueprint_fixture_tag_name(pkg, "ObjectProperty");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    if (mode != 0) {
        blueprint_fixture_buf value;
        memset(&value, 0, sizeof(value));
        blueprint_fixture_put_i32(&value, (int32_t)ref_count);
        for (size_t index = 0U; index < ref_count; ++index) {
            blueprint_fixture_put_i32(&value, (int32_t)(refs[index] + 1U));
        }
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&payload, n_nodes, nodes, 2U, 0U, NULL, value.data, value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    return blueprint_fixture_add_export(pkg, pkg->class_ed_graph_ref,
                                        blueprint_fixture_tag_name(pkg, name), payload.data,
                                        payload.size, script_end, 0U);
}

static void test_cross_node_links(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_graph_ref a_links[3];
    a_links[0] = blueprint_graph_make_ref(2, 0xB1U, 0xB2U, 0xB3U, 0xB4U);
    a_links[1] = blueprint_graph_make_null_ref();
    a_links[2] = blueprint_graph_make_ref(2, 0xC1U, 0xC2U, 0xC3U, 0xC4U);
    blueprint_graph_pin a_pins[1];
    memset(a_pins, 0, sizeof(a_pins));
    a_pins[0].owning_ref = 1;
    a_pins[0].guid[0] = 0xA1U;
    a_pins[0].guid[1] = 0xA2U;
    a_pins[0].guid[2] = 0xA3U;
    a_pins[0].guid[3] = 0xA4U;
    a_pins[0].links = a_links;
    a_pins[0].link_count = 3U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "NodeA", 0x11U, a_pins, 1U) == 0);

    blueprint_graph_ref b_links[1];
    b_links[0] = blueprint_graph_make_ref(1, 0xA1U, 0xA2U, 0xA3U, 0xA4U);
    blueprint_graph_pin b_pins[1];
    memset(b_pins, 0, sizeof(b_pins));
    b_pins[0].owning_ref = 2;
    b_pins[0].guid[0] = 0xB1U;
    b_pins[0].guid[1] = 0xB2U;
    b_pins[0].guid[2] = 0xB3U;
    b_pins[0].guid[3] = 0xB4U;
    b_pins[0].links = b_links;
    b_pins[0].link_count = 1U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "NodeB", 0x22U, b_pins, 1U) == 1);

    const uint32_t refs[2] = {0U, 1U};
    CHECK(add_graph_export(&pkg, "Graph", refs, 2U, 1) == 2);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 2U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(network != NULL);
    uasset_blueprint_graph_network_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(info));
    CHECK(info.state == UASSET_BLUEPRINT_GRAPH_SEMANTIC_NODES);
    CHECK(info.has_nodes_property == 1U && info.graph_export_index == 2U);
    CHECK(info.node_count == 2U && info.decoded_node_count == 2U);
    CHECK(info.pin_count == 2U && info.unresolved_link_count == 1U);

    uasset_blueprint_graph_node_info node_info;
    memset(&node_info, 0, sizeof(node_info));
    CHECK(uasset_blueprint_graph_network_get_node(network, 0U, &node_info, &error) == UASSET_OK);
    CHECK(node_info.state == UASSET_BLUEPRINT_NODE_DECODED && node_info.export_index == 0U);
    CHECK(node_info.pin_count == 1U && node_info.has_node_guid == 1U);
    const uint8_t expected_guid[4] = {0x11U, 0x00U, 0x00U, 0x00U};
    CHECK(memcmp(node_info.node_guid, expected_guid, 4U) == 0);

    uasset_blueprint_graph_pin_info pin_info;
    memset(&pin_info, 0, sizeof(pin_info));
    CHECK(uasset_blueprint_graph_network_get_pin(network, 0U, 0U, &pin_info, &error) == UASSET_OK);
    CHECK(pin_info.is_null == 0U && pin_info.owning_node == 1);
    CHECK(pin_info.linked_to_count == 3U && pin_info.pin_name.data != NULL);
    uasset_blueprint_graph_pin_info_release(&pin_info);

    uasset_blueprint_graph_link_info link_info;
    memset(&link_info, 0, sizeof(link_info));
    CHECK(uasset_blueprint_graph_network_get_pin_link(network, 0U, 0U, 0U, &link_info, &error) ==
          UASSET_OK);
    CHECK(link_info.is_null == 0U && link_info.resolved == 1U);
    CHECK(link_info.node_index == 1U && link_info.pin_index == 0U);
    CHECK(link_info.owning_node == 2);

    memset(&link_info, 0, sizeof(link_info));
    CHECK(uasset_blueprint_graph_network_get_pin_link(network, 0U, 0U, 1U, &link_info, &error) ==
          UASSET_OK);
    CHECK(link_info.is_null == 1U && link_info.resolved == 0U);
    CHECK(link_info.node_index == UINT32_MAX && link_info.pin_index == UINT32_MAX);
    CHECK(link_info.owning_node == 0);

    memset(&link_info, 0, sizeof(link_info));
    CHECK(uasset_blueprint_graph_network_get_pin_link(network, 0U, 0U, 2U, &link_info, &error) ==
          UASSET_OK);
    CHECK(link_info.is_null == 0U && link_info.resolved == 0U);
    CHECK(link_info.node_index == UINT32_MAX && link_info.pin_index == UINT32_MAX);
    CHECK(link_info.owning_node == 2);

    memset(&link_info, 0, sizeof(link_info));
    CHECK(uasset_blueprint_graph_network_get_pin_link(network, 1U, 0U, 0U, &link_info, &error) ==
          UASSET_OK);
    CHECK(link_info.resolved == 1U && link_info.node_index == 0U && link_info.pin_index == 0U);

    CHECK(uasset_blueprint_graph_network_get_pin_link(network, 0U, 0U, 9U, &link_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_blueprint_graph_network_release(network);
    blueprint_fixture_release_package(&pkg);
}

static void test_owner_mismatch_and_duplicates(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    /* Export 0 pins self-report owning ref 2; expected owner is 1. */
    blueprint_graph_ref links[1];
    links[0] = blueprint_graph_make_null_ref();
    blueprint_graph_pin pins[1];
    memset(pins, 0, sizeof(pins));
    pins[0].owning_ref = 2;
    pins[0].guid[0] = 0x51U;
    pins[0].links = links;
    pins[0].link_count = 0U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "MismatchNode", 0x31U, pins, 1U) == 0);
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "TargetNode", 0x32U, pins, 0U) == 1);
    const uint32_t mismatch_refs[1] = {0U};
    CHECK(add_graph_export(&pkg, "MismatchGraph", mismatch_refs, 1U, 1) == 2);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 2U, &format, &network, &error) ==
          UASSET_OK);
    uasset_blueprint_graph_network_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.malformed_node_count == 1U && info.decoded_node_count == 0U && info.pin_count == 0U);
    uasset_blueprint_graph_network_release(network);
    blueprint_fixture_release_package(&pkg);

    /* Duplicate Nodes reference makes (owner, pin GUID) ambiguous. */
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_graph_ref duplicate_links[1];
    duplicate_links[0] = blueprint_graph_make_ref(1, 0x61U, 0x62U, 0x63U, 0x64U);
    blueprint_graph_pin duplicate_pins[1];
    memset(duplicate_pins, 0, sizeof(duplicate_pins));
    duplicate_pins[0].owning_ref = 1;
    duplicate_pins[0].guid[0] = 0x61U;
    duplicate_pins[0].guid[1] = 0x62U;
    duplicate_pins[0].guid[2] = 0x63U;
    duplicate_pins[0].guid[3] = 0x64U;
    duplicate_pins[0].links = duplicate_links;
    duplicate_pins[0].link_count = 1U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "DupNode", 0x41U, duplicate_pins,
                          1U) == 0);
    const uint32_t duplicate_refs[2] = {0U, 0U};
    CHECK(add_graph_export(&pkg, "DupGraph", duplicate_refs, 2U, 1) == 1);
    network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 1U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.node_count == 2U && info.decoded_node_count == 2U);
    CHECK(info.unresolved_link_count == 2U);
    uasset_blueprint_graph_link_info link_info;
    memset(&link_info, 0, sizeof(link_info));
    CHECK(uasset_blueprint_graph_network_get_pin_link(network, 0U, 0U, 0U, &link_info, &error) ==
          UASSET_OK);
    CHECK(link_info.resolved == 0U && link_info.node_index == UINT32_MAX &&
          link_info.pin_index == UINT32_MAX);
    uasset_blueprint_graph_network_release(network);
    blueprint_fixture_release_package(&pkg);
}

static void test_empty_absent_and_unsupported(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t actor_ref = add_native_class(&pkg, "Actor", "/Script/Engine");
    blueprint_graph_pin empty_pins[1];
    memset(empty_pins, 0, sizeof(empty_pins));
    CHECK(add_node_export(&pkg, actor_ref, "ActorNode", 0x71U, empty_pins, 0U) == 0);
    const uint32_t actor_refs[1] = {0U};
    CHECK(add_graph_export(&pkg, "UnsupportedNodeGraph", actor_refs, 1U, 1) == 1);
    CHECK(add_graph_export(&pkg, "EmptyGraph", NULL, 0U, 1) == 2);
    CHECK(add_graph_export(&pkg, "AbsentGraph", NULL, 0U, 0) == 3);
    /* Graph-shaped payload but Blueprint class root. */
    blueprint_fixture_buf not_graph;
    memset(&not_graph, 0, sizeof(not_graph));
    blueprint_fixture_put_u8(&not_graph, 0U);
    blueprint_fixture_put_terminator(&not_graph);
    const int64_t not_graph_end = (int64_t)not_graph.size;
    blueprint_fixture_put_bool32(&not_graph, 0);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "NotAGraph"),
                                       not_graph.data, not_graph.size, not_graph_end, 0U) == 4);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* network = NULL;
    uasset_blueprint_graph_network_info info;
    memset(&info, 0, sizeof(info));

    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 1U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.state == UASSET_BLUEPRINT_GRAPH_SEMANTIC_NODES);
    CHECK(info.unsupported_node_count == 1U && info.decoded_node_count == 0U);
    uasset_blueprint_graph_node_info node_info;
    memset(&node_info, 0, sizeof(node_info));
    CHECK(uasset_blueprint_graph_network_get_node(network, 0U, &node_info, &error) == UASSET_OK);
    CHECK(node_info.state == UASSET_BLUEPRINT_NODE_UNSUPPORTED_CLASS);
    uasset_blueprint_graph_network_release(network);

    network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 2U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.state == UASSET_BLUEPRINT_GRAPH_SEMANTIC_EMPTY && info.has_nodes_property == 1U &&
          info.node_count == 0U);
    uasset_blueprint_graph_network_release(network);

    network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 3U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.state == UASSET_BLUEPRINT_GRAPH_SEMANTIC_EMPTY && info.has_nodes_property == 0U &&
          info.node_count == 0U);
    uasset_blueprint_graph_network_release(network);

    uasset_blueprint_graph_network* sentinel = (uasset_blueprint_graph_network*)(uintptr_t)0x55U;
    uasset_blueprint_graph_network* unchanged = sentinel;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 4U, &format, &unchanged, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel && error.message[0] != '\0');

    blueprint_fixture_release_package(&pkg);
}

static void test_null_pin_entry(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_graph_pin pins[2];
    memset(pins, 0, sizeof(pins));
    pins[0].is_null = 1;
    pins[1].owning_ref = 1;
    pins[1].guid[0] = 0x71U;
    pins[1].guid[1] = 0x72U;
    pins[1].guid[2] = 0x73U;
    pins[1].guid[3] = 0x74U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "NullPinNode", 0xA1U, pins, 2U) == 0);
    const uint32_t refs[1] = {0U};
    CHECK(add_graph_export(&pkg, "NullPinGraph", refs, 1U, 1) == 1);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 1U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(network != NULL);
    uasset_blueprint_graph_network_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.pin_count == 2U && info.decoded_node_count == 1U);

    uasset_blueprint_graph_pin_info pin_info;
    memset(&pin_info, 0xFF, sizeof(pin_info));
    CHECK(uasset_blueprint_graph_network_get_pin(network, 0U, 0U, &pin_info, &error) == UASSET_OK);
    uasset_blueprint_graph_pin_info expected;
    memset(&expected, 0, sizeof(expected));
    expected.struct_size = (uint32_t)sizeof(expected);
    expected.is_null = 1U;
    CHECK(memcmp(&pin_info, &expected, sizeof(expected)) == 0);

    memset(&pin_info, 0, sizeof(pin_info));
    CHECK(uasset_blueprint_graph_network_get_pin(network, 0U, 1U, &pin_info, &error) == UASSET_OK);
    CHECK(pin_info.is_null == 0U && pin_info.owning_node == 1);
    CHECK(pin_info.pin_name.data != NULL);
    uasset_blueprint_graph_pin_info_release(&pin_info);

    uasset_blueprint_graph_network_release(network);
    blueprint_fixture_release_package(&pkg);
}

static int add_node_export_ex(blueprint_fixture_pkg* pkg, int32_t class_ref, const char* name,
                              uint32_t guid_a, const blueprint_graph_pin* pins, size_t pin_count,
                              uint32_t object_flags, int is_cdo) {
    const uint32_t n_guid_name = blueprint_fixture_tag_name(pkg, "NodeGuid");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(pkg, "StructProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(pkg, "Guid");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value;
    memset(&value, 0, sizeof(value));
    blueprint_fixture_put_guid(&value, guid_a, 0xADU, 0xBEU, 0xEFU);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg->n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_guid_name, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    if (!is_cdo) {
        blueprint_fixture_put_bool32(&payload, 0);
        blueprint_graph_put_pin_array(pkg, &payload, pins, pin_count);
    }
    return blueprint_fixture_add_export(pkg, class_ref, blueprint_fixture_tag_name(pkg, name),
                                        payload.data, payload.size, script_end, object_flags);
}

static int add_reflected_graph_export(blueprint_fixture_pkg* pkg, const char* name,
                                      const uint32_t* node_refs, size_t node_count,
                                      const uint32_t* subgraph_refs, size_t subgraph_count) {
    const uint32_t n_schema = blueprint_fixture_tag_name(pkg, "Schema");
    const uint32_t n_nodes = blueprint_fixture_tag_name(pkg, "Nodes");
    const uint32_t n_subgraphs = blueprint_fixture_tag_name(pkg, "SubGraphs");
    const uint32_t n_editable = blueprint_fixture_tag_name(pkg, "bEditable");
    const uint32_t n_deletion = blueprint_fixture_tag_name(pkg, "bAllowDeletion");
    const uint32_t n_renaming = blueprint_fixture_tag_name(pkg, "bAllowRenaming");
    const uint32_t n_graph_guid = blueprint_fixture_tag_name(pkg, "GraphGuid");
    const uint32_t n_interface_guid = blueprint_fixture_tag_name(pkg, "InterfaceGuid");
    const uint32_t n_object_property = blueprint_fixture_tag_name(pkg, "ObjectProperty");
    const uint32_t n_array_property = blueprint_fixture_tag_name(pkg, "ArrayProperty");
    const uint32_t n_bool_property = blueprint_fixture_tag_name(pkg, "BoolProperty");
    const uint32_t n_struct_property = blueprint_fixture_tag_name(pkg, "StructProperty");
    const uint32_t n_guid = blueprint_fixture_tag_name(pkg, "Guid");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value;
    memset(&value, 0, sizeof(value));
    blueprint_fixture_put_i32(&value, pkg->obj_ed_graph_schema_ref);
    blueprint_fixture_put_tag_simple(&payload, n_schema, n_object_property, 0U, value.data,
                                     value.size);
    const blueprint_fixture_type_node object_array[] = {{n_array_property, 1},
                                                        {n_object_property, 0}};
    value.size = 0U;
    blueprint_fixture_put_i32(&value, (int32_t)node_count);
    for (size_t i = 0U; i < node_count; ++i) {
        blueprint_fixture_put_i32(&value, (int32_t)(node_refs[i] + 1U));
    }
    blueprint_fixture_put_tag(&payload, n_nodes, object_array, 2U, 0U, NULL, value.data,
                              value.size);
    blueprint_fixture_add_bool_tag(&payload, n_editable, n_bool_property, 1);
    blueprint_fixture_add_bool_tag(&payload, n_deletion, n_bool_property, 0);
    blueprint_fixture_add_bool_tag(&payload, n_renaming, n_bool_property, 1);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, (int32_t)subgraph_count);
    for (size_t i = 0U; i < subgraph_count; ++i) {
        blueprint_fixture_put_i32(&value, (int32_t)(subgraph_refs[i] + 1U));
    }
    blueprint_fixture_put_tag(&payload, n_subgraphs, object_array, 2U, 0U, NULL, value.data,
                              value.size);
    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0x55U, 0x66U, 0x77U, 0x88U);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg->n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_graph_guid, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0x99U, 0xAAU, 0xBBU, 0xCCU);
    {
        const blueprint_fixture_type_node nodes[] = {
            {n_struct_property, 1}, {n_guid, 1}, {pkg->n_core, 0}};
        blueprint_fixture_put_tag(&payload, n_interface_guid, nodes, 3U, 0x08U, NULL, value.data,
                                  value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    return blueprint_fixture_add_export(pkg, pkg->class_ed_graph_ref,
                                        blueprint_fixture_tag_name(pkg, name), payload.data,
                                        payload.size, script_end, 0U);
}

static int add_raw_graph_export(blueprint_fixture_pkg* pkg, const char* name,
                                uint32_t element_type) {
    const uint32_t n_nodes = blueprint_fixture_tag_name(pkg, "Nodes");
    const uint32_t n_array_property = blueprint_fixture_tag_name(pkg, "ArrayProperty");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value;
    memset(&value, 0, sizeof(value));
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_i32(&value, 42);
    const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {element_type, 0}};
    blueprint_fixture_put_tag(&payload, n_nodes, nodes, 2U, 0U, NULL, value.data, value.size);
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    return blueprint_fixture_add_export(pkg, pkg->class_ed_graph_ref,
                                        blueprint_fixture_tag_name(pkg, name), payload.data,
                                        payload.size, script_end, 0U);
}

static void test_reflected_fields_and_network_gates(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_graph_pin pins[1];
    memset(pins, 0, sizeof(pins));
    pins[0].owning_ref = 1;
    pins[0].guid[0] = 0x91U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "GNode", 0x19U, pins, 1U) == 0);
    /* Node with CDO flags and no marker/pins. */
    CHECK(add_node_export_ex(&pkg, pkg.class_ed_graph_node_ref, "CdoNode", 0x29U, NULL, 0U,
                             BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG, 1) == 1);
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "SlowNode", 0x39U, pins, 1U) == 2);
    CHECK(add_reflected_graph_export(&pkg, "RGraph", (const uint32_t[]){0U, 1U, 2U}, 3U,
                                     (const uint32_t[]){2U}, 1U) == 3);
    /* Nodes array with a non-object element type is unsupported. */
    CHECK(add_raw_graph_export(&pkg, "MalformedGraph",
                               blueprint_fixture_tag_name(&pkg, "IntProperty")) == 4);
    /* Non-local (import) node reference becomes a malformed node entry. */
    blueprint_fixture_buf payload = {0};
    {
        const uint32_t n_nodes = blueprint_fixture_tag_name(&pkg, "Nodes");
        const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
        const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
        blueprint_fixture_put_u8(&payload, 0U);
        blueprint_fixture_buf value = {0};
        blueprint_fixture_put_i32(&value, 1);
        blueprint_fixture_put_i32(&value, pkg.class_ed_graph_node_ref);
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&payload, n_nodes, nodes, 2U, 0U, NULL, value.data, value.size);
        blueprint_fixture_put_terminator(&payload);
    }
    const int64_t nonlocal_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_ref,
                                       blueprint_fixture_tag_name(&pkg, "NonLocalGraph"),
                                       payload.data, payload.size, nonlocal_end, 0U) == 5);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 3U, &format, &network, &error) ==
          UASSET_OK);
    uasset_blueprint_graph_network_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.decoded_node_count == 1U && info.pins_unavailable_node_count == 1U);
    CHECK(info.node_count == 3U);
    uasset_blueprint_graph_node_info node_info;
    memset(&node_info, 0, sizeof(node_info));
    CHECK(uasset_blueprint_graph_network_get_node(network, 1U, &node_info, &error) == UASSET_OK);
    CHECK(node_info.state == UASSET_BLUEPRINT_NODE_PINS_UNAVAILABLE &&
          node_info.export_index == 1U);

    uasset_blueprint_graph_reflected_info reflected;
    memset(&reflected, 0, sizeof(reflected));
    CHECK(uasset_blueprint_graph_network_get_reflected_info(network, &reflected, &error) ==
          UASSET_OK);
    CHECK(reflected.struct_size == (uint32_t)sizeof(reflected));
    CHECK(reflected.has_schema == 1U && reflected.schema_ref == pkg.obj_ed_graph_schema_ref);
    CHECK(reflected.has_editable == 1U && reflected.editable == 1U);
    CHECK(reflected.has_allow_deletion == 1U && reflected.allow_deletion == 0U);
    CHECK(reflected.has_allow_renaming == 1U && reflected.allow_renaming == 1U);
    CHECK(reflected.has_graph_guid == 1U && reflected.graph_guid[0] == 0x55U);
    CHECK(reflected.has_interface_guid == 1U && reflected.interface_guid[4] == 0xAAU);
    CHECK(reflected.has_subgraphs_property == 1U && reflected.subgraph_ref_count == 1U);
    CHECK(reflected.node_ref_count == 3U);
    int32_t raw_ref = 0;
    CHECK(uasset_blueprint_graph_network_get_subgraph_ref(network, 0U, &raw_ref, &error) ==
          UASSET_OK);
    CHECK(raw_ref == 3);
    CHECK(uasset_blueprint_graph_network_get_node_ref(network, 2U, &raw_ref, &error) == UASSET_OK);
    CHECK(raw_ref == 3);
    CHECK(uasset_blueprint_graph_network_get_subgraph_ref(network, 1U, &raw_ref, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_blueprint_graph_network_release(network);

    /* Pre-optimized Blueprint gate makes pins unavailable but still decodes the node. */
    uasset_blueprint_format old_format = format;
    old_format.blueprints_object_version = 3;
    network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 3U, &old_format, &network, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.pins_unavailable_node_count == 3U && info.decoded_node_count == 0U &&
          info.pin_count == 0U);
    uasset_blueprint_graph_network_release(network);

    /* Malformed Nodes property shape is rejected, not parsed as references. */
    network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 4U, &format, &network, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(network == NULL);

    /* Non-local node reference becomes a malformed node entry. */
    network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 5U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.malformed_node_count == 1U && info.node_count == 1U);
    CHECK(uasset_blueprint_graph_network_get_node(network, 0U, &node_info, &error) == UASSET_OK);
    CHECK(node_info.state == UASSET_BLUEPRINT_NODE_MALFORMED && node_info.export_index == 0U);
    uasset_blueprint_graph_network_release(network);
    blueprint_fixture_release_package(&pkg);
}

static void test_node_shaped_root_and_null_format(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_graph_pin pins[1];
    memset(pins, 0, sizeof(pins));
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "RootNode", 0x81U, pins, 0U) == 0);
    const uint32_t refs[1] = {0U};
    CHECK(add_graph_export(&pkg, "GraphForNullFormat", refs, 1U, 1) == 1);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* sentinel = (uasset_blueprint_graph_network*)(uintptr_t)0x55U;
    uasset_blueprint_graph_network* unchanged = sentinel;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 0U, &format, &unchanged, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel);

    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 1U, NULL, &unchanged, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(unchanged == sentinel && error.message[0] != '\0');

    blueprint_fixture_release_package(&pkg);
}

static void test_malformed_node_payload_and_refs(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    /* Node with a truncated Pins array (count claims one pin, body missing). */
    blueprint_graph_pin valid_pin;
    memset(&valid_pin, 0, sizeof(valid_pin));
    valid_pin.owning_ref = 1;
    valid_pin.guid[0] = 0x51U;
    valid_pin.guid[1] = 0x52U;
    valid_pin.guid[2] = 0x53U;
    valid_pin.guid[3] = 0x54U;
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    blueprint_graph_put_pin_array(&pkg, &payload, &valid_pin, 1U);
    /* Truncate the last byte of the pin body so the array is malformed. */
    CHECK(payload.size > 1U);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref,
                                       blueprint_fixture_tag_name(&pkg, "BrokenPinsNode"),
                                       payload.data, payload.size - 1U, script_end, 0U) == 0);
    /* Nodes reference export 0, then a malformed encoded element, then an import. */
    {
        const uint32_t n_nodes = blueprint_fixture_tag_name(&pkg, "Nodes");
        const uint32_t n_array = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
        const uint32_t n_object = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
        blueprint_fixture_buf graph;
        memset(&graph, 0, sizeof(graph));
        blueprint_fixture_put_u8(&graph, 0U);
        blueprint_fixture_buf value;
        memset(&value, 0, sizeof(value));
        blueprint_fixture_put_i32(&value, 3);
        blueprint_fixture_put_i32(&value, 1);
        blueprint_fixture_put_i32(&value, 0);
        blueprint_fixture_put_i32(&value, pkg.class_ed_graph_node_ref);
        const blueprint_fixture_type_node nodes[] = {{n_array, 1}, {n_object, 0}};
        blueprint_fixture_put_tag(&graph, n_nodes, nodes, 2U, 0U, NULL, value.data, value.size);
        blueprint_fixture_put_terminator(&graph);
        const int64_t graph_end = (int64_t)graph.size;
        blueprint_fixture_put_bool32(&graph, 0);
        CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_ref,
                                           blueprint_fixture_tag_name(&pkg, "BadRefGraph"),
                                           graph.data, graph.size, graph_end, 0U) == 1);
    }

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 1U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(network != NULL);
    uasset_blueprint_graph_network_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.node_count == 3U && info.malformed_node_count == 3U &&
          info.decoded_node_count == 0U);
    uasset_blueprint_graph_node_info node_info;
    memset(&node_info, 0, sizeof(node_info));
    CHECK(uasset_blueprint_graph_network_get_node(network, 0U, &node_info, &error) == UASSET_OK);
    CHECK(node_info.state == UASSET_BLUEPRINT_NODE_MALFORMED && node_info.export_index == 0U);
    int32_t raw_ref = 0;
    CHECK(uasset_blueprint_graph_network_get_node_ref(network, 0U, &raw_ref, &error) == UASSET_OK);
    CHECK(raw_ref == 1);
    CHECK(uasset_blueprint_graph_network_get_node_ref(network, 1U, &raw_ref, &error) == UASSET_OK);
    CHECK(raw_ref == 0);
    CHECK(uasset_blueprint_graph_network_get_node_ref(network, 2U, &raw_ref, &error) == UASSET_OK);
    CHECK(raw_ref == pkg.class_ed_graph_node_ref);
    uasset_blueprint_graph_network_release(network);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_cross_node_links();
    test_owner_mismatch_and_duplicates();
    test_empty_absent_and_unsupported();
    test_null_pin_entry();
    test_reflected_fields_and_network_gates();
    test_node_shaped_root_and_null_format();
    test_malformed_node_payload_and_refs();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
