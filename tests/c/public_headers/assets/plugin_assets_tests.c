// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_assets.h>

int main(void) {
    uasset_plugin_asset_context context = {0};
    uasset_plugin_asset_tail_info tail = {0};
    uasset_plugin_asset_class_info info = {0};
    uasset_plugin_asset_field_info field = {0};
    context.struct_size = (uint32_t)sizeof(context);
    tail.struct_size = (uint32_t)sizeof(tail);
    info.struct_size = (uint32_t)sizeof(info);
    field.struct_size = (uint32_t)sizeof(field);
    uasset_plugin_asset_payload_release(NULL);
    return context.struct_size == sizeof(context) && tail.struct_size == sizeof(tail) &&
                   info.struct_size == sizeof(info) && field.struct_size == sizeof(field)
               ? 0
               : 1;
}
