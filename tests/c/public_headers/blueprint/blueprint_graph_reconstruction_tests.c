// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_graph_reconstruction.h>

int main(void) {
    uasset_blueprint_graph_reconstruction_info info;
    uasset_blueprint_graph_role_info role_info;
    uasset_blueprint_graph_ref_info ref_info;
    uasset_blueprint_graph_reconstruction_graph_info graph_info;
    uasset_blueprint_graph_reflected_desc desc;
    info.struct_size = 0U;
    role_info.struct_size = 0U;
    ref_info.struct_size = 0U;
    graph_info.struct_size = 0U;
    desc.struct_size = 0U;
    (void)info;
    (void)role_info;
    (void)ref_info;
    (void)graph_info;
    (void)desc;
    (void)uasset_blueprint_decode_graph_reconstruction;
    (void)uasset_blueprint_graph_reconstruction_get_info;
    (void)uasset_blueprint_graph_reconstruction_get_role;
    (void)uasset_blueprint_graph_reconstruction_get_ref;
    (void)uasset_blueprint_graph_reconstruction_get_graph;
    (void)uasset_blueprint_graph_reconstruction_info_release;
    (void)uasset_blueprint_graph_ref_info_release;
    (void)uasset_blueprint_graph_reconstruction_graph_info_release;
    (void)uasset_blueprint_encode_graph_reflected_payload;
    (void)uasset_blueprint_graph_reconstruction_release;
    return 0;
}
