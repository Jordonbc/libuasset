// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_graph_reconstruction.h>
#include <libuasset/advanced/blueprint/blueprint_graph_semantic.h>
#include <libuasset/advanced/blueprint/blueprint_node_native.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include "support/blueprint/blueprint_fixture.h"
#include "support/blueprint/blueprint_graph_fixture.h"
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

/* Adds a node export with NodeGuid tag and optional native pin array. */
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

static void put_object_array_tag(blueprint_fixture_buf* payload, uint32_t property_name,
                                 const uint32_t* refs, size_t count, uint32_t array_property,
                                 uint32_t object_property) {
    blueprint_fixture_buf value;
    memset(&value, 0, sizeof(value));
    blueprint_fixture_put_i32(&value, (int32_t)count);
    for (size_t i = 0U; i < count; ++i) {
        blueprint_fixture_put_i32(&value, (int32_t)(refs[i] + 1U));
    }
    const blueprint_fixture_type_node nodes[] = {{array_property, 1}, {object_property, 0}};
    blueprint_fixture_put_tag(payload, property_name, nodes, 2U, 0U, NULL, value.data, value.size);
}

/* Adds a graph export with reflected graph fields and Nodes refs. */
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
    put_object_array_tag(&payload, n_nodes, node_refs, node_count, n_array_property,
                         n_object_property);
    blueprint_fixture_add_bool_tag(&payload, n_editable, n_bool_property, 1);
    blueprint_fixture_add_bool_tag(&payload, n_deletion, n_bool_property, 0);
    blueprint_fixture_add_bool_tag(&payload, n_renaming, n_bool_property, 1);
    put_object_array_tag(&payload, n_subgraphs, subgraph_refs, subgraph_count, n_array_property,
                         n_object_property);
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

/* Adds a Blueprint export with role graph reference arrays. */
static int add_blueprint_export(blueprint_fixture_pkg* pkg, const char* name,
                                const uint32_t* ubergraph, size_t ubergraph_count,
                                const uint32_t* functions, size_t function_count,
                                const uint32_t* events, size_t event_count,
                                const uint32_t* delegates, size_t delegate_count,
                                const uint32_t* macros, size_t macro_count) {
    const uint32_t n_array_property = blueprint_fixture_tag_name(pkg, "ArrayProperty");
    const uint32_t n_object_property = blueprint_fixture_tag_name(pkg, "ObjectProperty");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    if (ubergraph != NULL) {
        put_object_array_tag(&payload, blueprint_fixture_tag_name(pkg, "UbergraphPages"), ubergraph,
                             ubergraph_count, n_array_property, n_object_property);
    }
    if (functions != NULL) {
        put_object_array_tag(&payload, blueprint_fixture_tag_name(pkg, "FunctionGraphs"), functions,
                             function_count, n_array_property, n_object_property);
    }
    if (events != NULL) {
        put_object_array_tag(&payload, blueprint_fixture_tag_name(pkg, "EventGraphs"), events,
                             event_count, n_array_property, n_object_property);
    }
    if (delegates != NULL) {
        put_object_array_tag(&payload, blueprint_fixture_tag_name(pkg, "DelegateSignatureGraphs"),
                             delegates, delegate_count, n_array_property, n_object_property);
    }
    if (macros != NULL) {
        put_object_array_tag(&payload, blueprint_fixture_tag_name(pkg, "MacroGraphs"), macros,
                             macro_count, n_array_property, n_object_property);
    }
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    return blueprint_fixture_add_export(pkg, pkg->class_blueprint_ref,
                                        blueprint_fixture_tag_name(pkg, name), payload.data,
                                        payload.size, script_end, 0U);
}

static void test_full_role_reconstruction(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    const int32_t call_class =
        add_native_class(&pkg, "K2Node_CallFunction", "/Script/BlueprintGraph");

    blueprint_graph_ref links[1];
    links[0] = blueprint_graph_make_ref(2, 0xB1U, 0xB2U, 0xB3U, 0xB4U);
    blueprint_node_pin source_pins[1];
    memset(source_pins, 0, sizeof(source_pins));
    source_pins[0].owning_ref = 1;
    source_pins[0].guid[0] = 0xA1U;
    source_pins[0].guid[1] = 0xA2U;
    source_pins[0].guid[2] = 0xA3U;
    source_pins[0].guid[3] = 0xA4U;
    source_pins[0].name_index = blueprint_fixture_tag_name(&pkg, "Exec");
    source_pins[0].links = links;
    source_pins[0].link_count = 1U;

    blueprint_graph_ref back_links[1];
    back_links[0] = blueprint_graph_make_ref(1, 0xA1U, 0xA2U, 0xA3U, 0xA4U);
    blueprint_node_pin target_pins[1];
    memset(target_pins, 0, sizeof(target_pins));
    target_pins[0].owning_ref = 2;
    target_pins[0].guid[0] = 0xB1U;
    target_pins[0].guid[1] = 0xB2U;
    target_pins[0].guid[2] = 0xB3U;
    target_pins[0].guid[3] = 0xB4U;
    target_pins[0].name_index = blueprint_fixture_tag_name(&pkg, "Then");
    target_pins[0].links = back_links;
    target_pins[0].link_count = 1U;

    CHECK(add_node_export(&pkg, call_class, "DerivedCall", 0x11U, source_pins, 1U) == 0);
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "TargetNode", 0x22U, target_pins,
                          1U) == 1);

    /* Graph 2: ubergraph with both nodes and a SubGraphs reference to graph 6. */
    CHECK(add_reflected_graph_export(&pkg, "UberGraph", (const uint32_t[]){0U, 1U}, 2U,
                                     (const uint32_t[]){6U}, 1U) == 2);
    /* Graph 3: function graph with no nodes. */
    CHECK(add_reflected_graph_export(&pkg, "FunctionGraph", NULL, 0U, NULL, 0U) == 3);
    /* Graph 4: event graph with derived node 0. */
    CHECK(add_reflected_graph_export(&pkg, "EventGraph", (const uint32_t[]){0U}, 1U, NULL, 0U) ==
          4);
    /* Graph 5: delegate signature graph. */
    CHECK(add_reflected_graph_export(&pkg, "DelegateGraph", NULL, 0U, NULL, 0U) == 5);
    /* Graph 6: macro graph. */
    CHECK(add_reflected_graph_export(&pkg, "MacroGraph", (const uint32_t[]){1U}, 1U, NULL, 0U) ==
          6);

    const uint32_t uber_refs[1] = {2U};
    const uint32_t function_refs[1] = {3U};
    const uint32_t event_refs[1] = {4U};
    const uint32_t delegate_refs[1] = {5U};
    const uint32_t macro_refs[1] = {6U};
    CHECK(add_blueprint_export(&pkg, "BPAsset", uber_refs, 1U, function_refs, 1U, event_refs, 1U,
                               delegate_refs, 1U, macro_refs, 1U) == 7);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_reconstruction* reconstruction = NULL;
    CHECK(uasset_blueprint_decode_graph_reconstruction(pkg.package, 7U, &format, &reconstruction,
                                                       &error) == UASSET_OK);
    CHECK(reconstruction != NULL);
    uasset_blueprint_graph_reconstruction_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_blueprint_graph_reconstruction_get_info(reconstruction, &info, &error) ==
          UASSET_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(info));
    CHECK(info.blueprint_export_index == 7U &&
          info.blueprint_kind == UASSET_BLUEPRINT_OBJECT_BLUEPRINT && info.role_count == 5U);
    CHECK(info.class_path.data != NULL &&
          strcmp(info.class_path.data, "/Script/Engine.Blueprint") == 0);
    uasset_blueprint_graph_reconstruction_info_release(&info);

    uasset_blueprint_graph_role_info role;
    memset(&role, 0, sizeof(role));
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, &role, &error) ==
          UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_RESOLVED && role.ref_count == 1U &&
          role.resolved_graph_count == 1U && role.has_property == 1U);
    for (uint32_t ordinal = 0U; ordinal < UASSET_BLUEPRINT_GRAPH_ROLE_COUNT; ++ordinal) {
        memset(&role, 0, sizeof(role));
        CHECK(uasset_blueprint_graph_reconstruction_get_role(reconstruction, ordinal, &role,
                                                             &error) == UASSET_OK);
        CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_RESOLVED && role.ref_count == 1U);
    }

    uasset_blueprint_graph_ref_info ref;
    memset(&ref, 0, sizeof(ref));
    CHECK(uasset_blueprint_graph_reconstruction_get_ref(reconstruction,
                                                        UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES,
                                                        0U, &ref, &error) == UASSET_OK);
    CHECK(ref.state == UASSET_BLUEPRINT_GRAPH_REF_LOCAL_GRAPH && ref.raw_ref == 3 &&
          ref.export_index == 2U && ref.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_GRAPH &&
          ref.exact == 1U && ref.derived == 0U && ref.class_path.data != NULL &&
          strcmp(ref.class_path.data, "/Script/Engine.EdGraph") == 0);
    uasset_blueprint_graph_ref_info_release(&ref);

    uasset_blueprint_graph_reconstruction_graph_info graph;
    memset(&graph, 0, sizeof(graph));
    CHECK(uasset_blueprint_graph_reconstruction_get_graph(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, 0U, &graph, &error) ==
          UASSET_OK);
    CHECK(graph.struct_size == (uint32_t)sizeof(graph));
    CHECK(graph.graph_family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_GRAPH && graph.exact == 1U);
    CHECK(graph.has_schema == 1U && graph.schema_ref == pkg.obj_ed_graph_schema_ref);
    CHECK(graph.has_editable == 1U && graph.editable == 1U && graph.has_allow_deletion == 1U &&
          graph.allow_deletion == 0U && graph.has_allow_renaming == 1U &&
          graph.allow_renaming == 1U);
    CHECK(graph.has_graph_guid == 1U && graph.graph_guid[0] == 0x55U);
    CHECK(graph.has_interface_guid == 1U && graph.interface_guid[4] == 0xAAU);
    CHECK(graph.has_nodes_property == 1U && graph.node_ref_count == 2U &&
          graph.has_subgraphs_property == 1U && graph.subgraph_ref_count == 1U);
    CHECK(graph.semantic_state == UASSET_BLUEPRINT_GRAPH_SEMANTIC_NODES && graph.node_count == 2U &&
          graph.decoded_node_count == 2U && graph.pin_count == 2U &&
          graph.unresolved_link_count == 0U);
    uasset_blueprint_graph_reconstruction_graph_info_release(&graph);

    /* Endpoint/link validation through the decoded semantic network. */
    uasset_blueprint_graph_reconstruction_graph_info other;
    memset(&other, 0, sizeof(other));
    CHECK(uasset_blueprint_graph_reconstruction_get_graph(reconstruction,
                                                          UASSET_BLUEPRINT_GRAPH_ROLE_MACRO_GRAPHS,
                                                          0U, &other, &error) == UASSET_OK);
    CHECK(other.node_count == 1U && other.decoded_node_count == 1U && other.pin_count == 1U);
    uasset_blueprint_graph_reconstruction_graph_info_release(&other);

    uasset_blueprint_graph_reconstruction_release(reconstruction);
    blueprint_fixture_release_package(&pkg);
}

static void test_role_states(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    blueprint_node_pin pins[1];
    memset(pins, 0, sizeof(pins));
    pins[0].owning_ref = 1;
    pins[0].guid[0] = 0x41U;
    pins[0].name_index = blueprint_fixture_tag_name(&pkg, "Exec");
    CHECK(add_node_export(&pkg, pkg.class_ed_graph_node_ref, "Node", 0x51U, pins, 1U) == 0);
    CHECK(add_reflected_graph_export(&pkg, "Graph", (const uint32_t[]){0U}, 1U, NULL, 0U) == 1);

    const uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_object_property = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    const uint32_t n_int_property = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const uint32_t n_macro = blueprint_fixture_tag_name(&pkg, "MacroGraphs");
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    /* EventGraphs absent. FunctionGraphs empty. MacroGraphs wrong element type. */
    put_object_array_tag(&payload, blueprint_fixture_tag_name(&pkg, "UbergraphPages"), NULL, 0U,
                         n_array_property, n_object_property);
    put_object_array_tag(&payload, blueprint_fixture_tag_name(&pkg, "FunctionGraphs"), NULL, 0U,
                         n_array_property, n_object_property);
    {
        blueprint_fixture_buf value;
        memset(&value, 0, sizeof(value));
        blueprint_fixture_put_i32(&value, 1);
        blueprint_fixture_put_i32(&value, 7);
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_int_property, 0}};
        blueprint_fixture_put_tag(&payload, n_macro, nodes, 2U, 0U, NULL, value.data, value.size);
    }
    /* DelegateSignatureGraphs mixes local node, import, and local graph refs. */
    {
        blueprint_fixture_buf value;
        memset(&value, 0, sizeof(value));
        blueprint_fixture_put_i32(&value, 3);
        blueprint_fixture_put_i32(&value, 1);                      /* export 0 node */
        blueprint_fixture_put_i32(&value, pkg.class_ed_graph_ref); /* import */
        blueprint_fixture_put_i32(&value, 2);                      /* export 1 graph */
        const blueprint_fixture_type_node nodes[] = {{n_array_property, 1}, {n_object_property, 0}};
        blueprint_fixture_put_tag(&payload,
                                  blueprint_fixture_tag_name(&pkg, "DelegateSignatureGraphs"),
                                  nodes, 2U, 0U, NULL, value.data, value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "BPStates"), payload.data,
                                       payload.size, script_end, 0U) == 2);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_reconstruction* reconstruction = NULL;
    CHECK(uasset_blueprint_decode_graph_reconstruction(pkg.package, 2U, &format, &reconstruction,
                                                       &error) == UASSET_OK);
    uasset_blueprint_graph_role_info role;
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, &role, &error) ==
          UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_EMPTY && role.ref_count == 0U &&
          role.has_property == 1U);
    CHECK(uasset_blueprint_graph_reconstruction_get_role(reconstruction,
                                                         UASSET_BLUEPRINT_GRAPH_ROLE_EVENT_GRAPHS,
                                                         &role, &error) == UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_ABSENT && role.has_property == 0U);
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_FUNCTION_GRAPHS, &role, &error) ==
          UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_EMPTY);
    CHECK(uasset_blueprint_graph_reconstruction_get_role(reconstruction,
                                                         UASSET_BLUEPRINT_GRAPH_ROLE_MACRO_GRAPHS,
                                                         &role, &error) == UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_UNSUPPORTED);
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_DELEGATE_SIGNATURE_GRAPHS, &role,
              &error) == UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_MIXED && role.ref_count == 3U &&
          role.resolved_graph_count == 1U && role.non_graph_count == 1U &&
          role.unresolved_count == 1U);

    uasset_blueprint_graph_ref_info ref;
    CHECK(uasset_blueprint_graph_reconstruction_get_ref(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_DELEGATE_SIGNATURE_GRAPHS, 0U, &ref,
              &error) == UASSET_OK);
    CHECK(ref.state == UASSET_BLUEPRINT_GRAPH_REF_LOCAL_NON_GRAPH && ref.export_index == 0U &&
          ref.family == UASSET_BLUEPRINT_GRAPH_NODE_FAMILY_NODE);
    uasset_blueprint_graph_ref_info_release(&ref);
    CHECK(uasset_blueprint_graph_reconstruction_get_ref(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_DELEGATE_SIGNATURE_GRAPHS, 1U, &ref,
              &error) == UASSET_OK);
    CHECK(ref.state == UASSET_BLUEPRINT_GRAPH_REF_UNRESOLVED && ref.export_index == UINT32_MAX);
    uasset_blueprint_graph_ref_info_release(&ref);
    CHECK(uasset_blueprint_graph_reconstruction_get_ref(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_DELEGATE_SIGNATURE_GRAPHS, 2U, &ref,
              &error) == UASSET_OK);
    CHECK(ref.state == UASSET_BLUEPRINT_GRAPH_REF_LOCAL_GRAPH && ref.export_index == 1U);
    uasset_blueprint_graph_ref_info_release(&ref);

    uasset_blueprint_graph_reconstruction_graph_info graph;
    CHECK(uasset_blueprint_graph_reconstruction_get_graph(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_DELEGATE_SIGNATURE_GRAPHS, 0U, &graph,
              &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_blueprint_graph_reconstruction_get_role(reconstruction, 5U, &role, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_blueprint_graph_reconstruction_release(reconstruction);
    blueprint_fixture_release_package(&pkg);
}

static void test_encode_roundtrip(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    /* Ensure required property/type names exist in the package name table. */
    static const char* const names[] = {
        "Schema",         "Nodes",          "SubGraphs",
        "bEditable",      "bAllowDeletion", "bAllowRenaming",
        "GraphGuid",      "InterfaceGuid",  "UbergraphPages",
        "FunctionGraphs", "EventGraphs",    "DelegateSignatureGraphs",
        "MacroGraphs",    "ObjectProperty", "ArrayProperty",
        "BoolProperty",   "StructProperty", "Guid"};
    for (size_t i = 0U; i < sizeof(names) / sizeof(names[0]); ++i) {
        CHECK(blueprint_fixture_tag_name(&pkg, names[i]) != UINT32_MAX);
    }
    const int32_t call_class =
        add_native_class(&pkg, "K2Node_CallFunction", "/Script/BlueprintGraph");
    blueprint_node_pin pins[1];
    memset(pins, 0, sizeof(pins));
    pins[0].owning_ref = 1;
    pins[0].guid[0] = 0x61U;
    pins[0].name_index = blueprint_fixture_tag_name(&pkg, "Exec");
    CHECK(add_node_export(&pkg, call_class, "CallNode", 0x71U, pins, 1U) == 0);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    const uint32_t marker_words[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    /* Graph payload reconstructed from structured reflected fields. */
    uasset_blueprint_graph_reflected_desc graph_desc;
    memset(&graph_desc, 0, sizeof(graph_desc));
    graph_desc.struct_size = (uint32_t)sizeof(graph_desc);
    graph_desc.has_schema = 1U;
    graph_desc.schema_ref = pkg.obj_ed_graph_schema_ref;
    graph_desc.has_nodes = 1U;
    graph_desc.node_ref_count = 1U;
    graph_desc.node_refs = (const int32_t[]){1};
    graph_desc.has_subgraphs = 1U;
    graph_desc.subgraph_ref_count = 0U;
    graph_desc.has_editable = 1U;
    graph_desc.editable = 1U;
    graph_desc.has_allow_deletion = 1U;
    graph_desc.allow_deletion = 0U;
    graph_desc.has_allow_renaming = 1U;
    graph_desc.allow_renaming = 1U;
    graph_desc.has_graph_guid = 1U;
    graph_desc.graph_guid[0] = 0x55U;
    graph_desc.has_interface_guid = 0U;
    graph_desc.include_marker = 1U;
    graph_desc.marker_guid_words = marker_words;
    uint8_t* graph_payload = NULL;
    size_t graph_payload_size = 0U;
    CHECK(uasset_blueprint_encode_graph_reflected_payload(pkg.package, &format, &graph_desc,
                                                          &graph_payload, &graph_payload_size,
                                                          &error) == UASSET_OK);
    CHECK(graph_payload != NULL && graph_payload_size > 24U);
    const int64_t graph_script_end = (int64_t)graph_payload_size - 20;
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_ed_graph_ref, blueprint_fixture_tag_name(&pkg, "EncodedGraph"),
              graph_payload, graph_payload_size, graph_script_end, 0U) == 1);

    /* Blueprint payload from role references. */
    uasset_blueprint_graph_reflected_desc bp_desc;
    memset(&bp_desc, 0, sizeof(bp_desc));
    bp_desc.struct_size = (uint32_t)sizeof(bp_desc);
    const int32_t uber_ref = 2;
    bp_desc.ubergraph_pages = &uber_ref;
    bp_desc.ubergraph_pages_count = 1U;
    bp_desc.include_marker = 1U;
    bp_desc.marker_guid_words = marker_words;
    uint8_t* bp_payload = NULL;
    size_t bp_payload_size = 0U;
    CHECK(uasset_blueprint_encode_graph_reflected_payload(
              pkg.package, &format, &bp_desc, &bp_payload, &bp_payload_size, &error) == UASSET_OK);
    CHECK(bp_payload != NULL && bp_payload_size > 24U);
    uint8_t* bp_payload2 = NULL;
    size_t bp_payload2_size = 0U;
    CHECK(uasset_blueprint_encode_graph_reflected_payload(pkg.package, &format, &bp_desc,
                                                          &bp_payload2, &bp_payload2_size,
                                                          &error) == UASSET_OK);
    CHECK(bp_payload_size == bp_payload2_size &&
          memcmp(bp_payload, bp_payload2, bp_payload_size) == 0);
    uasset_buffer_release(bp_payload2);

    const int64_t bp_script_end = (int64_t)bp_payload_size - 20;
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "EncodedBlueprint"),
                                       bp_payload, bp_payload_size, bp_script_end, 0U) == 2);

    /* Decode through the Blueprint object API and reconstruction API. */
    uasset_blueprint_object* object = NULL;
    CHECK(uasset_blueprint_decode_object(pkg.package, 2U, &format, NULL, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info object_info;
    memset(&object_info, 0, sizeof(object_info));
    CHECK(uasset_blueprint_object_get_info(object, &object_info, &error) == UASSET_OK);
    CHECK(object_info.kind == UASSET_BLUEPRINT_OBJECT_BLUEPRINT);
    uasset_blueprint_object_release(object);

    uasset_blueprint_graph_reconstruction* reconstruction = NULL;
    CHECK(uasset_blueprint_decode_graph_reconstruction(pkg.package, 2U, &format, &reconstruction,
                                                       &error) == UASSET_OK);
    uasset_blueprint_graph_role_info role;
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, &role, &error) ==
          UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_RESOLVED && role.ref_count == 1U);
    uasset_blueprint_graph_reconstruction_graph_info graph;
    CHECK(uasset_blueprint_graph_reconstruction_get_graph(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, 0U, &graph, &error) ==
          UASSET_OK);
    CHECK(graph.export_index == 1U && graph.has_schema == 1U && graph.editable == 1U &&
          graph.has_graph_guid == 1U && graph.graph_guid[0] == 0x55U);
    CHECK(graph.decoded_node_count == 1U && graph.pin_count == 1U);
    uasset_blueprint_graph_reconstruction_graph_info_release(&graph);
    uasset_blueprint_graph_reconstruction_release(reconstruction);

    /* Package write/reopen preserves the encoded payloads and decodes again. */
    uint8_t* package_bytes = NULL;
    size_t package_size = 0U;
    CHECK(uasset_package_write_memory(pkg.package, NULL, &package_bytes, &package_size, &error) ==
          UASSET_OK);
    uasset_package* reopened =
        uasset_package_open_memory(package_bytes, package_size, NULL, &error);
    CHECK(reopened != NULL);
    reconstruction = NULL;
    CHECK(uasset_blueprint_decode_graph_reconstruction(reopened, 2U, &format, &reconstruction,
                                                       &error) == UASSET_OK);
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, &role, &error) ==
          UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_RESOLVED);
    uasset_blueprint_graph_reconstruction_release(reconstruction);
    uasset_package_release(reopened);
    uasset_buffer_release(package_bytes);
    uasset_buffer_release(bp_payload);
    uasset_buffer_release(graph_payload);
    blueprint_fixture_release_package(&pkg);
}

static void test_malformed_and_unsupported(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    /* Truncated Blueprint reflected tag payload. */
    blueprint_fixture_buf truncated;
    memset(&truncated, 0, sizeof(truncated));
    blueprint_fixture_put_u8(&truncated, 0U);
    blueprint_fixture_put_i32(&truncated, 0x7FFFFFF);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "BrokenBP"), truncated.data,
                                       truncated.size, 0U, 0U) == 0);
    /* Graph-shaped export used as a non-Blueprint root and missing encoding names. */
    const uint32_t n_array = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_object = blueprint_fixture_tag_name(&pkg, "ObjectProperty");
    blueprint_fixture_buf graph_payload;
    memset(&graph_payload, 0, sizeof(graph_payload));
    blueprint_fixture_put_u8(&graph_payload, 0U);
    put_object_array_tag(&graph_payload, blueprint_fixture_tag_name(&pkg, "Nodes"), NULL, 0U,
                         n_array, n_object);
    blueprint_fixture_put_terminator(&graph_payload);
    const int64_t script_end = (int64_t)graph_payload.size;
    blueprint_fixture_put_bool32(&graph_payload, 0);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_ed_graph_ref, blueprint_fixture_tag_name(&pkg, "PlainGraph"),
              graph_payload.data, graph_payload.size, script_end, 0U) == 1);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_reconstruction* sentinel =
        (uasset_blueprint_graph_reconstruction*)(uintptr_t)0x55U;
    uasset_blueprint_graph_reconstruction* unchanged = sentinel;
    CHECK(uasset_blueprint_decode_graph_reconstruction(pkg.package, 0U, &format, &unchanged,
                                                       &error) != UASSET_OK);
    CHECK(unchanged == sentinel && error.message[0] != '\0');
    CHECK(uasset_blueprint_decode_graph_reconstruction(
              pkg.package, 1U, &format, &unchanged, &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel);
    CHECK(uasset_blueprint_decode_graph_reconstruction(pkg.package, 9U, &format, &unchanged,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel);
    CHECK(uasset_blueprint_decode_graph_reconstruction(NULL, 0U, &format, &unchanged, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel);

    /* Encoding requires name-table property/type names; fails closed unchanged. */
    uasset_blueprint_graph_reflected_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = (uint32_t)sizeof(desc);
    desc.has_schema = 1U;
    desc.schema_ref = 1;
    uint8_t sentinel_byte = 0x7AU;
    uint8_t* out = &sentinel_byte;
    size_t out_size = 13U;
    CHECK(uasset_blueprint_encode_graph_reflected_payload(pkg.package, &format, &desc, &out,
                                                          &out_size, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(out == &sentinel_byte && out_size == 13U && sentinel_byte == 0x7AU);
    uasset_package_release(pkg.package);
}

static void test_malformed_graph_role_entry(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    /* Graph with an unsupported Nodes property shape referenced by a role. */
    const uint32_t n_nodes = blueprint_fixture_tag_name(&pkg, "Nodes");
    const uint32_t n_array = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const uint32_t n_int = blueprint_fixture_tag_name(&pkg, "IntProperty");
    blueprint_fixture_buf bad_graph;
    memset(&bad_graph, 0, sizeof(bad_graph));
    blueprint_fixture_put_u8(&bad_graph, 0U);
    {
        blueprint_fixture_buf value;
        memset(&value, 0, sizeof(value));
        blueprint_fixture_put_i32(&value, 1);
        blueprint_fixture_put_i32(&value, 1);
        const blueprint_fixture_type_node nodes[] = {{n_array, 1}, {n_int, 0}};
        blueprint_fixture_put_tag(&bad_graph, n_nodes, nodes, 2U, 0U, NULL, value.data, value.size);
    }
    blueprint_fixture_put_terminator(&bad_graph);
    const int64_t bad_end = (int64_t)bad_graph.size;
    blueprint_fixture_put_bool32(&bad_graph, 0);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_ref,
                                       blueprint_fixture_tag_name(&pkg, "MalformedGraphExport"),
                                       bad_graph.data, bad_graph.size, bad_end, 0U) == 0);
    blueprint_fixture_buf payload;
    memset(&payload, 0, sizeof(payload));
    blueprint_fixture_put_u8(&payload, 0U);
    /* Wrong role shape: ArrayProperty(IntProperty) array (unrelated element type). */
    {
        blueprint_fixture_buf value;
        memset(&value, 0, sizeof(value));
        blueprint_fixture_put_i32(&value, 1);
        blueprint_fixture_put_i32(&value, 7);
        const blueprint_fixture_type_node nodes[] = {
            {n_array, 1}, {blueprint_fixture_tag_name(&pkg, "IntProperty"), 0}};
        blueprint_fixture_put_tag(&payload, blueprint_fixture_tag_name(&pkg, "UbergraphPages"),
                                  nodes, 2U, 0U, NULL, value.data, value.size);
    }
    put_object_array_tag(&payload, blueprint_fixture_tag_name(&pkg, "FunctionGraphs"),
                         (const uint32_t[]){0U}, 1U, n_array,
                         blueprint_fixture_tag_name(&pkg, "ObjectProperty"));
    blueprint_fixture_put_terminator(&payload);
    const int64_t script_end = (int64_t)payload.size;
    blueprint_fixture_put_bool32(&payload, 0);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "BPBadRoles"), payload.data,
                                       payload.size, script_end, 0U) == 1);

    uasset_blueprint_format format = make_format();
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_blueprint_graph_reconstruction* reconstruction = NULL;
    CHECK(uasset_blueprint_decode_graph_reconstruction(pkg.package, 1U, &format, &reconstruction,
                                                       &error) == UASSET_OK);
    uasset_blueprint_graph_role_info role;
    memset(&role, 0, sizeof(role));
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, &role, &error) ==
          UASSET_OK);
    CHECK(reconstruction != NULL && role.state != UASSET_BLUEPRINT_GRAPH_ROLE_RESOLVED &&
          role.state != UASSET_BLUEPRINT_GRAPH_ROLE_ABSENT);
    memset(&role, 0, sizeof(role));
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_FUNCTION_GRAPHS, &role, &error) ==
          UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_MIXED && role.ref_count == 1U &&
          role.malformed_count == 1U);
    uasset_blueprint_graph_ref_info ref;
    memset(&ref, 0, sizeof(ref));
    CHECK(uasset_blueprint_graph_reconstruction_get_ref(reconstruction,
                                                        UASSET_BLUEPRINT_GRAPH_ROLE_FUNCTION_GRAPHS,
                                                        0U, &ref, &error) == UASSET_OK);
    CHECK(ref.state == UASSET_BLUEPRINT_GRAPH_REF_MALFORMED && ref.class_path.data != NULL);
    uasset_blueprint_graph_ref_info_release(&ref);
    uasset_blueprint_graph_reconstruction_graph_info graph;
    memset(&graph, 0, sizeof(graph));
    CHECK(uasset_blueprint_graph_reconstruction_get_graph(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_FUNCTION_GRAPHS, 0U, &graph, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_blueprint_graph_reconstruction_release(reconstruction);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_full_role_reconstruction();
    test_role_states();
    test_encode_roundtrip();
    test_malformed_and_unsupported();
    test_malformed_graph_role_entry();
    return GFailures == 0 ? 0 : 1;
}
