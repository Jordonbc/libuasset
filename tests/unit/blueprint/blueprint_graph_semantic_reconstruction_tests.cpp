// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include "support/blueprint/blueprint_fixture.h"
#include "support/blueprint/blueprint_write_fixture.h"
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_graph_reconstruction.h>
#include <libuasset/advanced/blueprint/blueprint_graph_semantic.h>

#include <cstring>

namespace {

void set_swapped(blueprint_fixture_pkg& pkg, bool swapped) {
    pkg.package->package.byte_swapped = swapped;
    pkg.package->package.summary.byte_swapped = swapped;
}

void test_swapped_graph_and_reconstruction() {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, true);
    static const char* const names[] = {"Nodes",        "ObjectProperty", "ArrayProperty",
                                        "BoolProperty", "bEditable",      "UbergraphPages"};
    for (const char* name : names) {
        CHECK(blueprint_fixture_tag_name(&pkg, name) != UINT32_MAX);
    }

    bp_format format = modern_format(1U, 1U);
    format.framework_object_version = 31;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    const uint32_t n_exec = blueprint_fixture_tag_name(&pkg, "Exec");
    const uint32_t n_cat = blueprint_fixture_tag_name(&pkg, "exec");
    const uint32_t n_sub = blueprint_fixture_tag_name(&pkg, "Sub");
    wire_buf wire;
    memset(&wire, 0, sizeof(wire));
    wire.swapped = 1U;
    put_i32(&wire, 1);
    put_bool(&wire, 0);
    put_i32(&wire, 1);
    put_guid(&wire, 0x11U, 0U, 0U, 0U);
    put_i32(&wire, 1);
    put_guid(&wire, 0x11U, 0U, 0U, 0U);
    put_name(&wire, n_exec, 0);
    put_u32(&wire, 0U);
    put_u8(&wire, 0xFFU);
    put_bool(&wire, 0);
    put_i32(&wire, 5);
    put_fstring_raw(&wire, "Tip", 3U);
    put_u8(&wire, 1U);
    put_name(&wire, n_cat, 0);
    put_name(&wire, n_sub, 0);
    put_i32(&wire, 0);
    put_u8(&wire, 0U);
    put_bool(&wire, 0);
    put_bool(&wire, 0);
    put_i32(&wire, 0);
    put_name(&wire, 0U, 0);
    put_guid(&wire, 1U, 2U, 3U, 4U);
    put_bool(&wire, 0);
    put_bool(&wire, 0);
    put_bool(&wire, 0);
    put_fstring_raw(&wire, "Default", 7U);
    put_fstring_raw(&wire, "Auto", 4U);
    put_i32(&wire, 0);
    put_u32(&wire, 0U);
    put_u8(&wire, 0xFFU);
    put_bool(&wire, 0);
    put_i32(&wire, 0);
    put_i32(&wire, 0);
    put_bool(&wire, 1);
    put_bool(&wire, 1);
    put_guid(&wire, 0x91U, 0x92U, 0x93U, 0x94U);
    put_u32(&wire, 0xA5U);
    const uint8_t* pins = wire.data;
    size_t pins_size = wire.size;
    CHECK(pins_size > 0U);

    uint8_t* node_payload = nullptr;
    size_t node_payload_size = 0U;
    CHECK(uasset_blueprint_encode_graph_payload(pkg.package, &format, nullptr, 0U, nullptr, 0U,
                                                pins, pins_size, 1U, nullptr, &node_payload,
                                                &node_payload_size, &error) == UASSET_OK);
    const int64_t node_script_end = (int64_t)node_payload_size - (int64_t)pins_size - 4;
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_ed_graph_node_ref,
                                       blueprint_fixture_tag_name(&pkg, "SwappedNode"),
                                       node_payload, node_payload_size, node_script_end, 0U) == 0);

    uasset_blueprint_graph_reflected_desc graph_desc;
    memset(&graph_desc, 0, sizeof(graph_desc));
    graph_desc.struct_size = (uint32_t)sizeof(graph_desc);
    const int32_t node_export_refs[1] = {1};
    graph_desc.has_nodes = 1U;
    graph_desc.node_ref_count = 1U;
    graph_desc.node_refs = node_export_refs;
    graph_desc.has_editable = 1U;
    graph_desc.editable = 1U;
    graph_desc.include_marker = 1U;
    uint8_t* graph_payload = nullptr;
    size_t graph_payload_size = 0U;
    CHECK(uasset_blueprint_encode_graph_reflected_payload(pkg.package, &format, &graph_desc,
                                                          &graph_payload, &graph_payload_size,
                                                          &error) == UASSET_OK);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_ed_graph_ref, blueprint_fixture_tag_name(&pkg, "SwappedGraph"),
              graph_payload, graph_payload_size, (int64_t)graph_payload_size - 4, 0U) == 1);

    uasset_blueprint_graph_reflected_desc bp_desc;
    memset(&bp_desc, 0, sizeof(bp_desc));
    bp_desc.struct_size = (uint32_t)sizeof(bp_desc);
    const int32_t graph_export_refs[1] = {2};
    bp_desc.ubergraph_pages = graph_export_refs;
    bp_desc.ubergraph_pages_count = 1U;
    bp_desc.include_marker = 1U;
    uint8_t* bp_payload = nullptr;
    size_t bp_payload_size = 0U;
    CHECK(uasset_blueprint_encode_graph_reflected_payload(
              pkg.package, &format, &bp_desc, &bp_payload, &bp_payload_size, &error) == UASSET_OK);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "SwappedBP"), bp_payload,
                                       bp_payload_size, (int64_t)bp_payload_size - 4, 0U) == 2);

    uasset_blueprint_pin_list* auto_pins = nullptr;
    uint64_t auto_pins_offset = 0U;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 0U, &format, &auto_pins,
                                                 &auto_pins_offset, &error) == UASSET_OK);
    CHECK(auto_pins != nullptr && uasset_blueprint_pin_list_count(auto_pins) == 1U);
    uasset_blueprint_pin_list_release(auto_pins);

    /* Pre-optimized gate rejects automatic pin discovery in swapped packages too. */
    bp_format old_format = format;
    old_format.blueprints_object_version = 3U;
    auto_pins = nullptr;
    CHECK(uasset_blueprint_decode_node_pins_auto(pkg.package, 0U, &old_format, &auto_pins,
                                                 &auto_pins_offset,
                                                 &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(auto_pins == nullptr);

    uasset_blueprint_graph_network* network = nullptr;
    CHECK(uasset_blueprint_decode_graph_network(pkg.package, 1U, &format, &network, &error) ==
          UASSET_OK);
    uasset_blueprint_graph_network_info net_info;
    memset(&net_info, 0, sizeof(net_info));
    CHECK(uasset_blueprint_graph_network_get_info(network, &net_info, &error) == UASSET_OK);
    CHECK(net_info.decoded_node_count == 1U && net_info.pin_count == 1U);
    uasset_blueprint_graph_reflected_info reflected;
    memset(&reflected, 0, sizeof(reflected));
    CHECK(uasset_blueprint_graph_network_get_reflected_info(network, &reflected, &error) ==
          UASSET_OK);
    CHECK(reflected.has_editable == 1U && reflected.editable == 1U &&
          reflected.node_ref_count == 1U);
    uasset_blueprint_graph_network_release(network);

    /* Reconstruction of a Blueprint export whose role array contains an import. */
    bp_format role_format = format;
    role_format.framework_object_version = 31;
    (void)role_format;
    uasset_blueprint_graph_reconstruction* reconstruction = nullptr;
    CHECK(uasset_blueprint_decode_graph_reconstruction(pkg.package, 2U, &format, &reconstruction,
                                                       &error) == UASSET_OK);
    uasset_blueprint_graph_role_info role;
    memset(&role, 0, sizeof(role));
    CHECK(uasset_blueprint_graph_reconstruction_get_role(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, &role, &error) ==
          UASSET_OK);
    CHECK(role.state == UASSET_BLUEPRINT_GRAPH_ROLE_RESOLVED && role.ref_count == 1U);
    uasset_blueprint_graph_reconstruction_graph_info graph;
    memset(&graph, 0, sizeof(graph));
    CHECK(uasset_blueprint_graph_reconstruction_get_graph(
              reconstruction, UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES, 0U, &graph, &error) ==
          UASSET_OK);
    CHECK(graph.export_index == 1U && graph.decoded_node_count == 1U && graph.pin_count == 1U &&
          graph.editable == 1U);
    uasset_blueprint_graph_reconstruction_graph_info_release(&graph);
    uasset_blueprint_graph_reconstruction_release(reconstruction);
    uasset_buffer_release(bp_payload);
    uasset_buffer_release(graph_payload);
    uasset_buffer_release(node_payload);
    blueprint_fixture_release_package(&pkg);
}

} // namespace

int main() {
    test_swapped_graph_and_reconstruction();
    return GFailures == 0 ? 0 : 1;
}
