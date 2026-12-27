// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/blueprint_validation.h>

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

static uasset_blueprint_format make_format(void) {
    uasset_blueprint_format format = {0};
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

typedef struct fixture_names {
    uint32_t pin_name;
    uint32_t pin_cat;
    uint32_t pin_sub;
    uint32_t member;
    uint32_t guid_type;
    uint32_t struct_type;
    uint32_t object_type;
    uint32_t buf_type;
    uint32_t array_type;
    uint32_t name_type;
    uint32_t map_type;
    uint32_t str_type;
    uint32_t int_type;
    uint32_t bool_type;
    uint32_t var_struct;
    uint32_t schema;
    uint32_t nodes;
    uint32_t subgraphs;
    uint32_t graph_guid;
    uint32_t node_guid;
    uint32_t node_comment;
    uint32_t prop_guids;
    uint32_t new_vars;
    uint32_t var_name;
    uint32_t var_guid;
    uint32_t var_a;
    uint32_t var_b;
    uint32_t var_c;
    uint32_t legacy_name;
    uint32_t core;
} fixture_names;

static void init_names(blueprint_fixture_pkg* pkg, fixture_names* names) {
    memset(names, 0, sizeof(*names));
    names->core = pkg->n_core;
    names->pin_name = blueprint_fixture_tag_name(pkg, "PinNameValue");
    names->pin_cat = blueprint_fixture_tag_name(pkg, "PinCategory");
    names->pin_sub = blueprint_fixture_tag_name(pkg, "PinSubCategory");
    names->member = blueprint_fixture_tag_name(pkg, "MemberName");
    names->guid_type = blueprint_fixture_tag_name(pkg, "Guid");
    names->struct_type = blueprint_fixture_tag_name(pkg, "StructProperty");
    names->object_type = blueprint_fixture_tag_name(pkg, "ObjectProperty");
    names->buf_type = blueprint_fixture_tag_name(pkg, "BoolProperty");
    names->array_type = blueprint_fixture_tag_name(pkg, "ArrayProperty");
    names->name_type = blueprint_fixture_tag_name(pkg, "NameProperty");
    names->map_type = blueprint_fixture_tag_name(pkg, "MapProperty");
    names->str_type = blueprint_fixture_tag_name(pkg, "StrProperty");
    names->int_type = blueprint_fixture_tag_name(pkg, "IntProperty");
    names->bool_type = blueprint_fixture_tag_name(pkg, "BoolProperty");
    names->var_struct = blueprint_fixture_tag_name(pkg, "BPVariableDescription");
    names->schema = blueprint_fixture_tag_name(pkg, "Schema");
    names->nodes = blueprint_fixture_tag_name(pkg, "Nodes");
    names->subgraphs = blueprint_fixture_tag_name(pkg, "SubGraphs");
    names->graph_guid = blueprint_fixture_tag_name(pkg, "GraphGuid");
    names->node_guid = blueprint_fixture_tag_name(pkg, "NodeGuid");
    names->node_comment = blueprint_fixture_tag_name(pkg, "NodeComment");
    names->prop_guids = blueprint_fixture_tag_name(pkg, "PropertyGuids");
    names->new_vars = blueprint_fixture_tag_name(pkg, "NewVariables");
    names->var_name = blueprint_fixture_tag_name(pkg, "VarName");
    names->var_guid = blueprint_fixture_tag_name(pkg, "VarGuid");
    names->var_a = blueprint_fixture_tag_name(pkg, "VarA");
    names->var_b = blueprint_fixture_tag_name(pkg, "VarB");
    names->var_c = blueprint_fixture_tag_name(pkg, "VarC");
    names->legacy_name = blueprint_fixture_tag_name(pkg, "LegacyName");
}

static void append_pin(blueprint_fixture_buf* array, const fixture_names* names, int32_t owner,
                       uint32_t id_a, int link_kind, int32_t link_owner, uint32_t link_id_a) {
    blueprint_fixture_put_bool32(array, 0);
    blueprint_fixture_put_i32(array, owner);
    blueprint_fixture_put_guid(array, id_a, 1U, 2U, 3U);
    blueprint_fixture_put_i32(array, owner);
    blueprint_fixture_put_guid(array, id_a, 1U, 2U, 3U);
    blueprint_fixture_put_name(array, names->pin_name);
    blueprint_fixture_put_ftext_none(array, NULL);
    blueprint_fixture_put_i32(array, 5);
    blueprint_fixture_put_fstring(array, "Tip");
    blueprint_fixture_put_u8(array, 1U);
    blueprint_fixture_put_name(array, names->pin_cat);
    blueprint_fixture_put_name(array, names->pin_sub);
    blueprint_fixture_put_i32(array, 0);
    blueprint_fixture_put_u8(array, 0U);
    blueprint_fixture_put_bool32(array, 0);
    blueprint_fixture_put_bool32(array, 0);
    blueprint_fixture_put_i32(array, 0);
    blueprint_fixture_put_name(array, names->member);
    blueprint_fixture_put_guid(array, 1U, 2U, 3U, 4U);
    blueprint_fixture_put_bool32(array, 0);
    blueprint_fixture_put_bool32(array, 0);
    blueprint_fixture_put_bool32(array, 0);
    blueprint_fixture_put_fstring(array, "Default");
    blueprint_fixture_put_fstring(array, "Auto");
    blueprint_fixture_put_i32(array, 0);
    blueprint_fixture_put_ftext_none(array, NULL);
    if (link_kind == 0) {
        blueprint_fixture_put_i32(array, 0);
    } else {
        blueprint_fixture_put_i32(array, 1);
        blueprint_fixture_put_bool32(array, 0);
        blueprint_fixture_put_i32(array, link_owner);
        blueprint_fixture_put_guid(array, link_id_a, 1U, 2U, 3U);
    }
    blueprint_fixture_put_i32(array, 0); /* SubPins */
    blueprint_fixture_put_bool32(array, 1);
    blueprint_fixture_put_bool32(array, 1);
    blueprint_fixture_put_guid(array, 0x91U, 0x92U, 0x93U, 0x94U);
    blueprint_fixture_put_u32(array, 0xA5U);
}

static void build_pin_array(blueprint_fixture_buf* pins, const fixture_names* names, int invalid) {
    if (!invalid) {
        blueprint_fixture_put_i32(pins, 2);
        append_pin(pins, names, 2, 0xA0U, 1, 3, 0xB0U);
        append_pin(pins, names, 3, 0xB0U, 1, 2, 0xA0U);
    } else {
        blueprint_fixture_put_i32(pins, 3);
        append_pin(pins, names, 2, 0xA0U, 1, 2, 0xC0U); /* missing pin C0 on node 0 */
        append_pin(pins, names, 3, 0xA0U, 1, 4, 0xA0U); /* wrong owner + duplicate pin */
        append_pin(pins, names, 2, 0xB0U, 0, 0, 0U);    /* node1 export index2 owner must be 3 */
    }
}

static void build_node_payload(blueprint_fixture_buf* payload, const fixture_names* names,
                               uint32_t node_guid, const blueprint_fixture_buf* pins,
                               int64_t* script_end) {
    blueprint_fixture_put_u8(payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_guid(&value, node_guid, 0x11U, 0x22U, 0x33U);
    const blueprint_fixture_type_node guid_nodes[] = {
        {names->struct_type, 1}, {names->guid_type, 1}, {names->core, 0}};
    blueprint_fixture_put_tag(payload, names->node_guid, guid_nodes, 3U, 0x08U, NULL, value.data,
                              value.size);
    value.size = 0U;
    blueprint_fixture_put_fstring(&value, "node");
    blueprint_fixture_put_tag_simple(payload, names->node_comment, names->str_type, 0U, value.data,
                                     value.size);
    blueprint_fixture_put_terminator(payload);
    *script_end = (int64_t)payload->size;
    blueprint_fixture_put_bool32(payload, 0);
    blueprint_fixture_put_bytes(payload, pins->data, pins->size);
}

static void build_variable(blueprint_fixture_buf* var, const fixture_names* names,
                           uint32_t var_name_idx, uint32_t guid_a) {
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_name(&value, var_name_idx);
    blueprint_fixture_put_tag_simple(var, names->var_name, names->name_type, 0U, value.data,
                                     value.size);
    value.size = 0U;
    blueprint_fixture_put_guid(&value, guid_a, 0x44U, 0x55U, 0x66U);
    const blueprint_fixture_type_node guid_nodes[] = {
        {names->struct_type, 1}, {names->guid_type, 1}, {names->core, 0}};
    blueprint_fixture_put_tag(var, names->var_guid, guid_nodes, 3U, 0x08U, NULL, value.data,
                              value.size);
    blueprint_fixture_put_terminator(var);
}

static void put_map_entry(blueprint_fixture_buf* map, uint32_t name_idx, uint32_t guid_a) {
    blueprint_fixture_put_name(map, name_idx);
    blueprint_fixture_put_guid(map, guid_a, 0x44U, 0x55U, 0x66U);
}

static void build_blueprint_payload(blueprint_fixture_buf* payload, const fixture_names* names,
                                    int invalid, int64_t* script_end) {
    blueprint_fixture_put_u8(payload, 0U);
    blueprint_fixture_buf value = {0};
    if (!invalid) {
        blueprint_fixture_put_i32(&value, 0);
        blueprint_fixture_put_i32(&value, 2);
        put_map_entry(&value, names->var_a, 0x10U);
        put_map_entry(&value, names->var_b, 0x20U);
    } else {
        blueprint_fixture_put_i32(&value, 0);
        blueprint_fixture_put_i32(&value, 3);
        put_map_entry(&value, names->var_a, 0x10U);
        put_map_entry(&value, names->var_a, 0x20U);
        put_map_entry(&value, names->var_b, 0x10U);
    }
    const blueprint_fixture_type_node map_nodes[] = {{names->map_type, 2},
                                                     {names->name_type, 0},
                                                     {names->struct_type, 1},
                                                     {names->guid_type, 1},
                                                     {names->core, 0}};
    blueprint_fixture_put_tag(payload, names->prop_guids, map_nodes, 5U, 0U, NULL, value.data,
                              value.size);

    blueprint_fixture_buf vars = {0};
    if (!invalid) {
        blueprint_fixture_buf var_a = {0};
        blueprint_fixture_buf var_b = {0};
        build_variable(&var_a, names, names->var_a, 0x10U);
        build_variable(&var_b, names, names->var_b, 0x20U);
        blueprint_fixture_put_i32(&vars, 2);
        blueprint_fixture_put_bytes(&vars, var_a.data, var_a.size);
        blueprint_fixture_put_bytes(&vars, var_b.data, var_b.size);
    } else {
        blueprint_fixture_buf var_a1 = {0};
        blueprint_fixture_buf var_a2 = {0};
        blueprint_fixture_buf var_c = {0};
        blueprint_fixture_buf var_b = {0};
        build_variable(&var_a1, names, names->var_a, 0x10U);
        build_variable(&var_a2, names, names->var_a, 0x10U);
        build_variable(&var_c, names, names->var_c, 0x60U);
        build_variable(&var_b, names, names->var_b, 0x20U);
        blueprint_fixture_put_i32(&vars, 4);
        blueprint_fixture_put_bytes(&vars, var_a1.data, var_a1.size);
        blueprint_fixture_put_bytes(&vars, var_a2.data, var_a2.size);
        blueprint_fixture_put_bytes(&vars, var_c.data, var_c.size);
        blueprint_fixture_put_bytes(&vars, var_b.data, var_b.size);
    }
    value.size = 0U;
    blueprint_fixture_put_bytes(&value, vars.data, vars.size);
    const blueprint_fixture_type_node var_nodes[] = {
        {names->array_type, 1}, {names->struct_type, 1}, {names->var_struct, 1}, {names->core, 0}};
    blueprint_fixture_put_tag(payload, names->new_vars, var_nodes, 4U, 0U, NULL, value.data,
                              value.size);

    if (invalid) {
        uint8_t guid10[16] = {0};
        uint8_t guid_unknown[16] = {0};
        uint8_t guid20[16] = {0};
        blueprint_fixture_buf bytes = {0};
        blueprint_fixture_put_guid(&bytes, 0x10U, 0x44U, 0x55U, 0x66U);
        memcpy(guid10, bytes.data, 16U);
        bytes.size = 0U;
        blueprint_fixture_put_guid(&bytes, 0xF0U, 0x44U, 0x55U, 0x66U);
        memcpy(guid_unknown, bytes.data, 16U);
        bytes.size = 0U;
        blueprint_fixture_put_guid(&bytes, 0x20U, 0x44U, 0x55U, 0x66U);
        memcpy(guid20, bytes.data, 16U);
        value.size = 0U;
        blueprint_fixture_put_fstring(&value, "redirect");
        blueprint_fixture_put_tag(payload, names->legacy_name,
                                  (const blueprint_fixture_type_node[]){{names->str_type, 0}}, 1U,
                                  0x02U, guid10, value.data, value.size);
        blueprint_fixture_put_tag(payload, names->var_c,
                                  (const blueprint_fixture_type_node[]){{names->str_type, 0}}, 1U,
                                  0x02U, guid_unknown, value.data, value.size);
        blueprint_fixture_put_tag(payload, names->var_b,
                                  (const blueprint_fixture_type_node[]){{names->str_type, 0}}, 1U,
                                  0x02U, guid20, value.data, value.size);
    }
    blueprint_fixture_put_terminator(payload);
    *script_end = (int64_t)payload->size;
    blueprint_fixture_put_bool32(payload, 0);
}

static void build_graph_payload(blueprint_fixture_buf* payload, const fixture_names* names,
                                int invalid, int64_t* script_end) {
    blueprint_fixture_put_u8(payload, 0U);
    blueprint_fixture_buf value = {0};
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_tag_simple(payload, names->schema, names->object_type, 0U, value.data,
                                     value.size);
    value.size = 0U;
    if (!invalid) {
        blueprint_fixture_put_i32(&value, 2);
        blueprint_fixture_put_i32(&value, 2);
        blueprint_fixture_put_i32(&value, 3);
    } else {
        blueprint_fixture_put_i32(&value, 3);
        blueprint_fixture_put_i32(&value, 2);
        blueprint_fixture_put_i32(&value, 4);
        blueprint_fixture_put_i32(&value, 0);
    }
    const blueprint_fixture_type_node array_obj[] = {{names->array_type, 1},
                                                     {names->object_type, 0}};
    blueprint_fixture_put_tag(payload, names->nodes, array_obj, 2U, 0U, NULL, value.data,
                              value.size);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, invalid ? 1 : 0);
    if (invalid) {
        blueprint_fixture_put_i32(&value, 2);
    }
    blueprint_fixture_put_tag(payload, names->subgraphs, array_obj, 2U, 0U, NULL, value.data,
                              value.size);
    value.size = 0U;
    blueprint_fixture_put_guid(&value, 0x51U, 0x52U, 0x53U, 0x54U);
    const blueprint_fixture_type_node guid_nodes[] = {
        {names->struct_type, 1}, {names->guid_type, 1}, {names->core, 0}};
    blueprint_fixture_put_tag(payload, names->graph_guid, guid_nodes, 3U, 0x08U, NULL, value.data,
                              value.size);
    blueprint_fixture_put_terminator(payload);
    *script_end = (int64_t)payload->size;
    blueprint_fixture_put_bool32(payload, 0);
}

static uint32_t count_kind(const uasset_blueprint_graph_validation* report, uint32_t kind) {
    uint32_t count = 0U;
    const uint32_t total = uasset_blueprint_graph_validation_diagnostic_count(report);
    for (uint32_t index = 0U; index < total; ++index) {
        uasset_blueprint_validation_diagnostic diagnostic;
        memset(&diagnostic, 0, sizeof(diagnostic));
        if (uasset_blueprint_graph_validation_get_diagnostic(report, index, &diagnostic, NULL) ==
                UASSET_OK &&
            diagnostic.kind == kind) {
            ++count;
        }
    }
    return count;
}

static void test_valid_graph_and_blueprint(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    fixture_names names;
    init_names(&pkg, &names);
    blueprint_fixture_buf graph_payload = {0};
    int64_t script_end = 0;
    build_graph_payload(&graph_payload, &names, 0, &script_end);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_ed_graph_ref, blueprint_fixture_tag_name(&pkg, "Graph"),
              graph_payload.data, graph_payload.size, script_end, 0U) == 0);
    blueprint_fixture_buf pins0 = {0};
    blueprint_fixture_put_i32(&pins0, 1);
    append_pin(&pins0, &names, 2, 0xA0U, 1, 3, 0xB0U);
    blueprint_fixture_buf node0 = {0};
    build_node_payload(&node0, &names, 0xA1U, &pins0, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref,
                                       blueprint_fixture_tag_name(&pkg, "NodeA"), node0.data,
                                       node0.size, script_end, 0U) == 1);
    blueprint_fixture_buf pins1 = {0};
    blueprint_fixture_put_i32(&pins1, 1);
    append_pin(&pins1, &names, 3, 0xB0U, 1, 2, 0xA0U);
    blueprint_fixture_buf node1 = {0};
    build_node_payload(&node1, &names, 0xB1U, &pins1, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref,
                                       blueprint_fixture_tag_name(&pkg, "NodeB"), node1.data,
                                       node1.size, script_end, 0U) == 2);
    blueprint_fixture_buf bp_payload = {0};
    build_blueprint_payload(&bp_payload, &names, 0, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "BP"), bp_payload.data,
                                       bp_payload.size, script_end, 0U) == 3);

    uasset_blueprint_format format = make_format();
    uasset_blueprint_graph_validation* report = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_validate_package_graphs(pkg.package, &format, NULL, &report, &error) ==
          UASSET_OK);
    CHECK(report != NULL);
    uasset_blueprint_validation_summary summary;
    memset(&summary, 0, sizeof(summary));
    CHECK(uasset_blueprint_graph_validation_get_summary(report, &summary, &error) == UASSET_OK);
    CHECK(summary.blueprint_count == 1U && summary.graph_count == 1U && summary.node_count == 2U &&
          summary.variable_count == 2U);
    CHECK(summary.pin_count == 2U && summary.pin_reference_count == 2U);
    CHECK(summary.diagnostic_count == 0U && summary.error_count == 0U &&
          summary.warning_count == 0U && summary.info_count == 0U);
    uasset_blueprint_graph_validation_release(report);
    blueprint_fixture_release_package(&pkg);
}

static void test_invalid_graph_and_blueprint(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg));
    fixture_names names;
    init_names(&pkg, &names);
    blueprint_fixture_buf graph_payload = {0};
    int64_t script_end = 0;
    build_graph_payload(&graph_payload, &names, 1, &script_end);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_ed_graph_ref, blueprint_fixture_tag_name(&pkg, "BadGraph"),
              graph_payload.data, graph_payload.size, script_end, 0U) == 0);
    blueprint_fixture_buf pins = {0};
    build_pin_array(&pins, &names, 1);
    blueprint_fixture_buf node0 = {0};
    build_node_payload(&node0, &names, 0xD0U, &pins, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref,
                                       blueprint_fixture_tag_name(&pkg, "BadNodeA"), node0.data,
                                       node0.size, script_end, 0U) == 1);
    blueprint_fixture_buf pins1 = {0};
    blueprint_fixture_put_i32(&pins1, 1);
    append_pin(&pins1, &names, 2, 0xE0U, 0, 0, 0U);
    blueprint_fixture_buf node1 = {0};
    build_node_payload(&node1, &names, 0xD0U, &pins1, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref,
                                       blueprint_fixture_tag_name(&pkg, "BadNodeB"), node1.data,
                                       node1.size, script_end, 0U) == 2);
    blueprint_fixture_buf bp_payload = {0};
    build_blueprint_payload(&bp_payload, &names, 1, &script_end);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "BadBP"), bp_payload.data,
                                       bp_payload.size, script_end, 0U) == 3);

    uasset_blueprint_format format = make_format();
    uasset_blueprint_graph_validation* report = NULL;
    uasset_error error = {0};
    CHECK(uasset_blueprint_validate_package_graphs(pkg.package, &format, NULL, &report, &error) ==
          UASSET_OK);
    CHECK(report != NULL);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_DUPLICATE_NODE_GUID) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_DUPLICATE_PIN_ID) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_PIN_OWNING_NODE_MISMATCH) >= 2U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_PIN_REF_MISSING_PIN) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_PIN_REF_MISSING_NODE) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_GRAPH_NODE_REF_NOT_NODE) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_GRAPH_NODE_REF_INVALID) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_GRAPH_SUBGRAPH_REF_INVALID) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_DUPLICATE_PROPERTY_NAME) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_DUPLICATE_PROPERTY_GUID) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_DUPLICATE_VAR_GUID) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_VAR_GUID_UNMAPPED) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_VAR_GUID_MISMATCH) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_PROPERTY_GUID_REDIRECT) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_PROPERTY_NAME_GUID_MISMATCH) >= 1U);
    CHECK(count_kind(report, UASSET_BP_VALIDATION_UNKNOWN_PROPERTY_GUID) >= 1U);

    uasset_blueprint_validation_summary summary;
    memset(&summary, 0, sizeof(summary));
    CHECK(uasset_blueprint_graph_validation_get_summary(report, &summary, &error) == UASSET_OK);
    CHECK(summary.blueprint_count == 1U && summary.graph_count == 1U && summary.node_count == 2U &&
          summary.variable_count == 4U);
    CHECK(summary.diagnostic_count == uasset_blueprint_graph_validation_diagnostic_count(report));
    CHECK(summary.error_count > 0U && summary.warning_count > 0U && summary.info_count > 0U);
    uasset_blueprint_graph_validation_release(report);
    blueprint_fixture_release_package(&pkg);
}

int main(void) {
    test_valid_graph_and_blueprint();
    test_invalid_graph_and_blueprint();
    if (GFailures != 0) {
        fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
