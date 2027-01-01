// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_node_native.h>

int main(void) {
    uasset_blueprint_graph_node_class_info class_info = {0};
    uasset_blueprint_user_pin_info pin_info = {0};
    uasset_blueprint_node_native_info node_info = {0};
    uasset_blueprint_node_payload_desc node_desc = {0};
    class_info.struct_size = (uint32_t)sizeof(class_info);
    pin_info.struct_size = (uint32_t)sizeof(pin_info);
    node_info.struct_size = (uint32_t)sizeof(node_info);
    node_desc.struct_size = (uint32_t)sizeof(node_desc);
    (void)class_info;
    (void)pin_info;
    (void)node_info;
    (void)node_desc;
    (void)uasset_blueprint_classify_graph_node_export;
    (void)uasset_blueprint_classify_graph_node_class;
    (void)uasset_blueprint_node_payload_kind_for_class_path;
    (void)uasset_blueprint_decode_user_pin_infos;
    (void)uasset_blueprint_encode_user_pin_infos;
    (void)uasset_blueprint_user_pin_list_count;
    (void)uasset_blueprint_user_pin_list_get;
    (void)uasset_blueprint_user_pin_info_release;
    (void)uasset_blueprint_user_pin_list_release;
    (void)uasset_blueprint_decode_dynamic_cast_payload;
    (void)uasset_blueprint_encode_dynamic_cast_payload;
    (void)uasset_blueprint_decode_dynamic_cast_payload_form;
    (void)uasset_blueprint_encode_dynamic_cast_payload_form;
    (void)UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_ENUM_BYTE;
    (void)UASSET_BLUEPRINT_DYNAMIC_CAST_PAYLOAD_LEGACY_BOOL32;
    (void)uasset_blueprint_decode_node_native;
    (void)uasset_blueprint_graph_get_class_info;
    (void)uasset_blueprint_node_native_get_info;
    (void)uasset_blueprint_node_native_pin_count;
    (void)uasset_blueprint_node_native_get_pin;
    (void)uasset_blueprint_node_native_user_pin_count;
    (void)uasset_blueprint_node_native_get_user_pin;
    (void)uasset_blueprint_node_native_get_opaque_tail;
    (void)uasset_blueprint_node_native_release;
    (void)uasset_blueprint_encode_node_payload;
    return 0;
}
