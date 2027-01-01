// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_graph_semantic.h>

int main(void) {
    uasset_blueprint_graph_network_info info;
    uasset_blueprint_graph_node_info node_info;
    uasset_blueprint_graph_pin_info pin_info;
    uasset_blueprint_graph_link_info link_info;
    uasset_blueprint_graph_reflected_info reflected_info;
    info.struct_size = 0U;
    node_info.struct_size = 0U;
    pin_info.struct_size = 0U;
    link_info.struct_size = 0U;
    reflected_info.struct_size = 0U;
    (void)info;
    (void)node_info;
    (void)pin_info;
    (void)link_info;
    (void)reflected_info;
    (void)uasset_blueprint_graph_network_get_reflected_info;
    (void)uasset_blueprint_graph_network_get_subgraph_ref;
    (void)uasset_blueprint_graph_network_get_node_ref;
    (void)uasset_blueprint_decode_graph_network;
    (void)uasset_blueprint_graph_network_get_info;
    (void)uasset_blueprint_graph_network_get_node;
    (void)uasset_blueprint_graph_network_get_pin;
    (void)uasset_blueprint_graph_network_get_pin_link;
    (void)uasset_blueprint_graph_network_get_pin_detail;
    (void)uasset_blueprint_graph_network_get_pin_sub_link;
    (void)uasset_blueprint_graph_network_get_pin_parent_link;
    (void)uasset_blueprint_graph_network_get_pin_reference_pass_through_link;
    (void)uasset_blueprint_graph_network_get_node_class;
    (void)uasset_blueprint_graph_pin_info_release;
    (void)uasset_blueprint_graph_network_release;
    return 0;
}
