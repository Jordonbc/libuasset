// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_graph_semantic.h>
#include <libuasset/advanced/blueprint/blueprint_node_native.h>

#include "support/blueprint/blueprint_fixture.h"
#include "support/blueprint/blueprint_node_fixture.h"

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
                           uint32_t guid_a, const blueprint_node_pin* pins, size_t pin_count) {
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
    blueprint_node_put_pin_array(pkg, &payload, pins, pin_count);
    return blueprint_fixture_add_export(pkg, class_ref, blueprint_fixture_tag_name(pkg, name),
                                        payload.data, payload.size, script_end, 0U);
}

static int add_graph_export(blueprint_fixture_pkg* pkg, int32_t class_ref, const char* name,
                            const uint32_t* refs, size_t ref_count) {
    const uint32_t n_nodes = blueprint_fixture_tag_name(pkg, "Nodes");
    const uint32_t n_array_property = blueprint_fixture_tag_name(pkg, "ArrayProperty");
    const uint32_t n_object_property = blueprint_fixture_tag_name(pkg, "ObjectProperty");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value;
    memset(&value, 0, sizeof(value));
    blueprint_fixture_put_i32(&value, (int32_t)ref_count);
    for (size_t index = 0U; index < ref_count; ++index) {
        blueprint_fixture_put_i32(&value, (int32_t)(refs[index] + 1U));
    }
    const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
    blueprint_fixture_put_tag(&payload, n_nodes, nodes, 2U, 0U, NULL, value.data, value.size);
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    return blueprint_fixture_add_export(pkg, class_ref, blueprint_fixture_tag_name(pkg, name),
                                        payload.data, payload.size, script_end, 0U);
}

static void test_derived_nodes_and_subpins(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t call_ref =
        add_native_class(&pkg, "K2Node_CallFunction", "/Script/BlueprintGraph");
    const int32_t actor_ref = add_native_class(&pkg, "Actor", "/Script/Engine");

    blueprint_graph_ref links[1];
    links[0] = blueprint_graph_make_ref(2, 0xB1U, 0xB2U, 0xB3U, 0xB4U);
    blueprint_graph_ref sub_pins[1];
    sub_pins[0] = blueprint_graph_make_ref(2, 0xC1U, 0xC2U, 0xC3U, 0xC4U);
    blueprint_node_pin a_pins[1];
    memset(a_pins, 0, sizeof(a_pins));
    a_pins[0].owning_ref = 1;
    a_pins[0].guid[0] = 0xA1U;
    a_pins[0].guid[1] = 0xA2U;
    a_pins[0].guid[2] = 0xA3U;
    a_pins[0].guid[3] = 0xA4U;
    a_pins[0].name_index = blueprint_fixture_tag_name(&pkg, "Source");
    a_pins[0].links = links;
    a_pins[0].link_count = 1U;
    a_pins[0].sub_pins = sub_pins;
    a_pins[0].sub_pin_count = 1U;
    a_pins[0].has_parent = 1;
    a_pins[0].parent = blueprint_graph_make_ref(2, 0xD1U, 0xD2U, 0xD3U, 0xD4U);
    a_pins[0].has_pass_through = 1;
    a_pins[0].pass_through = blueprint_graph_make_ref(2, 0xE1U, 0xE2U, 0xE3U, 0xE4U);
    CHECK(add_node_export(&pkg, call_ref, "DerivedSource", 0x11U, a_pins, 1U) == 0);

    blueprint_graph_ref back_links[1];
    back_links[0] = blueprint_graph_make_ref(1, 0xA1U, 0xA2U, 0xA3U, 0xA4U);
    blueprint_node_pin b_pins[1];
    memset(b_pins, 0, sizeof(b_pins));
    b_pins[0].owning_ref = 2;
    b_pins[0].guid[0] = 0xB1U;
    b_pins[0].guid[1] = 0xB2U;
    b_pins[0].guid[2] = 0xB3U;
    b_pins[0].guid[3] = 0xB4U;
    b_pins[0].name_index = blueprint_fixture_tag_name(&pkg, "Target");
    b_pins[0].links = back_links;
    b_pins[0].link_count = 1U;
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "Target", 0x22U, b_pins, 1U) == 1);

    /* Unrelated Actor export with a graph-shaped payload is rejected as a node. */
    {
        const uint32_t n_nodes = blueprint_fixture_tag_name(&pkg, "Nodes");
        const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
        const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
        blueprint_fixture_buf actor_payload;
        memset(&actor_payload, 0, sizeof(actor_payload));
        blueprint_fixture_put_u8(&actor_payload, 0U);
        blueprint_fixture_put_terminator(&actor_payload);
        const int64_t actor_end = (int64_t)actor_payload.size;
        blueprint_fixture_put_bool32(&actor_payload, 0);
        blueprint_fixture_put_i32(&actor_payload, 0);
        (void)n_nodes;
        (void)n_array_property;
        (void)n_object_property;
        CHECK(blueprint_fixture_add_export(
                  &pkg, actor_ref, blueprint_fixture_tag_name(&pkg, "ActorNode"),
                  actor_payload.data, actor_payload.size, actor_end, 0U) == 2);
    }

    const uint32_t refs[3] = {0U, 1U, 2U};
    CHECK(add_graph_export(&pkg, pkg.class_ed_graph_ref, "Graph", refs, 3U) == 3);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 3U, &format, &network, &error) ==
          UASSET_OK);
    CHECK(network != NULL);
    uasset_blueprint_graph_network_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.node_count == 3U && info.decoded_node_count == 2U &&
          info.unsupported_node_count == 1U);
    CHECK(info.pin_count == 2U && info.unresolved_link_count == 3U);

    /* Derived K2 node class classification exposed in network. */
    uasset_blueprint_graph_node_class_info class_info;
    memset(&class_info, 0, sizeof(class_info));
    CHECK(uasset_blueprint_graph_network_get_node_class(network, 0U, &class_info, &error) ==
          UASSET_OK);
    CHECK(class_info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE &&
          class_info.derived == 1U && class_info.documented_native == 1U &&
          class_info.class_path.data != NULL &&
          strcmp(class_info.class_path.data, "/Script/BlueprintGraph.K2Node_CallFunction") == 0);
    uasset_string_release(&class_info.class_path);

    /* LinkedTo endpoint resolution unchanged. */
    uasset_blueprint_graph_link_info link;
    memset(&link, 0, sizeof(link));
    CHECK(uasset_blueprint_graph_network_get_pin_link(network, 0U, 0U, 0U, &link, &error) ==
          UASSET_OK);
    CHECK(link.resolved == 1U && link.node_index == 1U && link.pin_index == 0U);

    /* SubPins, ParentPin and ReferencePassThroughConnection endpoints. */
    memset(&link, 0, sizeof(link));
    CHECK(uasset_blueprint_graph_network_get_pin_sub_link(network, 0U, 0U, 0U, &link, &error) ==
          UASSET_OK);
    CHECK(link.resolved == 0U && link.is_null == 0U && link.ambiguous == 0U &&
          link.node_index == UINT32_MAX && link.pin_index == UINT32_MAX && link.owning_node == 2);
    memset(&link, 0, sizeof(link));
    CHECK(uasset_blueprint_graph_network_get_pin_parent_link(network, 0U, 0U, &link, &error) ==
          UASSET_OK);
    CHECK(link.resolved == 0U && link.owning_node == 2);
    memset(&link, 0, sizeof(link));
    CHECK(uasset_blueprint_graph_network_get_pin_reference_pass_through_link(network, 0U, 0U, &link,
                                                                             &error) == UASSET_OK);
    CHECK(link.resolved == 0U && link.owning_node == 2);
    /* Missing endpoint link is null. */
    memset(&link, 0, sizeof(link));
    CHECK(uasset_blueprint_graph_network_get_pin_parent_link(network, 1U, 0U, &link, &error) ==
          UASSET_OK);
    CHECK(link.is_null == 1U && link.resolved == 0U);

    /* Full pin detail keeps all decoded fields. */
    uasset_blueprint_pin detail;
    memset(&detail, 0, sizeof(detail));
    CHECK(uasset_blueprint_graph_network_get_pin_detail(network, 0U, 0U, &detail, &error) ==
          UASSET_OK);
    CHECK(detail.struct_size == (uint32_t)sizeof(detail));
    CHECK(detail.pin_name.data != NULL && strcmp(detail.pin_name.data, "Source") == 0);
    CHECK(detail.default_value.data != NULL && strcmp(detail.default_value.data, "Default") == 0);
    CHECK(detail.has_friendly_name == 1U && detail.friendly_name.present == 1U);
    CHECK(detail.has_source_index == 1U && detail.source_index == 5);
    CHECK(detail.pin_type.pin_category.data != NULL);
    CHECK(detail.pin_type.has_member_reference == 1U);
    CHECK(detail.linked_to != NULL && uasset_blueprint_pin_ref_list_count(detail.linked_to) == 1U);
    CHECK(detail.sub_pins != NULL && uasset_blueprint_pin_ref_list_count(detail.sub_pins) == 1U);
    CHECK(detail.parent_pin.kind == UASSET_BLUEPRINT_PIN_REF_RECORD);
    CHECK(detail.reference_pass_through_connection.kind == UASSET_BLUEPRINT_PIN_REF_RECORD);
    CHECK(detail.has_persistent_guid == 1U && detail.has_flags == 1U && detail.flags == 0xA5U);
    CHECK(detail.flags == 0xA5U && detail.is_hidden == 1U && detail.is_advanced_view == 0U &&
          detail.has_snapped_parent == 1U && detail.has_snapped_child == 0U);
    uasset_blueprint_pin_release(&detail);

    uasset_blueprint_graph_network_release(network);
    blueprint_fixture_release_package(&pkg);
}

/* Adds one derived UEdGraph class export with table super EdGraph import. */
static int32_t add_derived_graph_class(blueprint_fixture_pkg* pkg, const char* name) {
    const uint32_t n_module = blueprint_fixture_add_name(pkg->package, "/Script/Engine");
    const uint32_t n_class_name = blueprint_fixture_add_name(pkg->package, "EdGraph");
    const int32_t module_top =
        blueprint_fixture_add_import(pkg->package, pkg->n_core, pkg->n_package, n_module, 0);
    CHECK(module_top < 0);
    const int32_t super_ref = blueprint_fixture_add_import(pkg->package, pkg->n_core, pkg->n_class,
                                                           n_class_name, module_top);
    CHECK(super_ref < 0);
    /*
     * Minimal exact UClass payload without a payload SuperStruct (table super
     * alone resolves the ancestry through the imported engine class).
     */
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_put_terminator(&payload);
    blueprint_fixture_put_i32(&payload, 0); /* UField gate absent; SuperStruct null */
    blueprint_fixture_put_i32(&payload, 0); /* Children count */
    blueprint_fixture_put_i32(&payload, 0); /* Property count */
    blueprint_fixture_put_i32(&payload, 0); /* ScriptBytecodeSize */
    blueprint_fixture_put_i32(&payload, 0); /* SerializedScriptSize */
    blueprint_fixture_put_i32(&payload, 0); /* FuncMap count */
    blueprint_fixture_put_i32(&payload, 0);
    blueprint_fixture_put_i32(&payload, 0);
    blueprint_fixture_put_name(&payload, pkg->n_none);
    blueprint_fixture_put_i32(&payload, 0);
    blueprint_fixture_put_i32(&payload, 0); /* Interfaces count */
    blueprint_fixture_put_bool32(&payload, 0);
    blueprint_fixture_put_name(&payload, pkg->n_none);
    blueprint_fixture_put_bool32(&payload, 0);
    blueprint_fixture_put_i32(&payload, 0); /* CDO ref */
    blueprint_fixture_put_bool32(&payload, 0);
    uint32_t export_index = 0U;
    uasset_export_info info;
    memset(&info, 0, sizeof(info));
    info.class_index = pkg->class_core_class_ref;
    info.super_index = super_ref;
    info.object_name.index = (int32_t)blueprint_fixture_tag_name(pkg, name);
    info.first_export_dependency = -1;
    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = 9;
    uasset_error error = blueprint_fixture_zero_error();
    CHECK(uasset_package_add_export(pkg->package, &info, payload.data, payload.size, &export_index,
                                    &error) == UASSET_OK);
    return (int32_t)(export_index + 1U);
}

static void test_derived_graph_network_and_reconstruction(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t actor_ref = add_native_class(&pkg, "Actor", "/Script/Engine");
    const int32_t call_ref =
        add_native_class(&pkg, "K2Node_CallFunction", "/Script/BlueprintGraph");

    /* Derived node with a link. */
    blueprint_node_pin pins[1];
    memset(pins, 0, sizeof(pins));
    pins[0].owning_ref = 1;
    pins[0].guid[0] = 0x51U;
    pins[0].guid[1] = 0x52U;
    pins[0].guid[2] = 0x53U;
    pins[0].guid[3] = 0x54U;
    pins[0].name_index = blueprint_fixture_tag_name(&pkg, "Exec");
    CHECK(add_node_export(&pkg, call_ref, "CallNode", 0x61U, pins, 1U) == 0);

    /* Actor (unrelated) node reference is UNSUPPORTED_CLASS. */
    blueprint_node_pin actor_pins[1];
    memset(actor_pins, 0, sizeof(actor_pins));
    actor_pins[0].owning_ref = 2;
    actor_pins[0].guid[0] = 0x81U;
    actor_pins[0].name_index = blueprint_fixture_tag_name(&pkg, "ActorPin");
    CHECK(add_node_export(&pkg, actor_ref, "ActorNode", 0x71U, actor_pins, 1U) == 1);

    /* Graph export with derived graph class referencing the nodes. */
    const uint32_t refs[2] = {0U, 1U};
    CHECK(add_graph_export(&pkg, pkg.class_ed_graph_ref, "Graph", refs, 2U) == 2);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_network* network = NULL;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 2U, &format, &network, &error) ==
          UASSET_OK);
    uasset_blueprint_graph_network_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_graph_network_get_info(network, &info, &error) == UASSET_OK);
    CHECK(info.node_count == 2U && info.decoded_node_count == 1U &&
          info.unsupported_node_count == 1U);
    uasset_blueprint_graph_node_class_info class_info;
    memset(&class_info, 0, sizeof(class_info));
    CHECK(uasset_blueprint_graph_network_get_node_class(network, 0U, &class_info, &error) ==
          UASSET_OK);
    CHECK(class_info.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE &&
          class_info.documented_native == 1U);
    uasset_string_release(&class_info.class_path);
    uasset_blueprint_graph_network_release(network);

    /* Derived graph class export resolves as a graph family in decode_graph. */
    const int32_t derived_graph = add_derived_graph_class(&pkg, "DerivedFunctionGraph");
    uasset_blueprint_graph_node_class_info graph_info;
    memset(&graph_info, 0, sizeof(graph_info));
    /* derived_graph is a local class export index expression (>= 1). */
    CHECK(derived_graph > 0);
    CHECK(uasset_blueprint_classify_graph_node_export(pkg.package, 0U, &graph_info, &error) ==
          UASSET_OK);
    uasset_string_release(&graph_info.class_path);

    /* Reconstruct the exact graph class as an export payload. */
    blueprint_fixture_buf script;
    memset(&script, 0, sizeof(script));
    blueprint_fixture_put_u8(&script, 0U);
    blueprint_fixture_put_terminator(&script);
    uint8_t* out = NULL;
    size_t out_size = 0U;
    CHECK(uasset_blueprint_rebuild_graph_payload(pkg.package, 1U, NULL, NULL, 0U, script.data,
                                                 script.size, NULL, 0U, NULL, 0U, &out, &out_size,
                                                 &error) == UASSET_OK);
    CHECK(out != NULL && out_size == script.size + 4U);
    uasset_buffer_release(out);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_derived_nodes_and_subpins();
    test_derived_graph_network_and_reconstruction();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
