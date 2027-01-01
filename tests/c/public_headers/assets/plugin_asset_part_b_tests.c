// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_asset_part_b.h>

int main(void) {
    uasset_plugin_part_b_class_info info = {0};
    uasset_plugin_part_b_rigvm_link link = {0};
    info.struct_size = (uint32_t)sizeof(info);
    link.struct_size = (uint32_t)sizeof(link);
    uasset_plugin_part_b_rigvm_link_release(NULL);
    return info.struct_size == sizeof(info) && link.struct_size == sizeof(link) ? 0 : 1;
}
