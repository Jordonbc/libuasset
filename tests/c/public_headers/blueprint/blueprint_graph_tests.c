// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_graph.h>

int main(void) {
    uasset_blueprint_field_value field;
    uasset_blueprint_pin_identity pin_identity;
    uasset_blueprint_link_identity link_identity;
    uasset_blueprint_link_update link_update;
    field.field_id = 0U;
    pin_identity.owning_node = 0;
    link_identity.new_owning_node = 0;
    link_update.to_owning_node = 0;
    (void)field;
    (void)pin_identity;
    (void)link_identity;
    (void)link_update;
    (void)uasset_blueprint_encode_graph_payload;
    (void)uasset_blueprint_rebuild_graph_payload;
    (void)uasset_blueprint_pin_array_edit_links;
    return 0;
}
