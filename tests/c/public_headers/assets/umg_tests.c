// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/umg.h>

int main(void) {
    uasset_umg_widget_tree_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    uasset_umg_widget_tree_release(NULL);
    return info.struct_size == sizeof(info) && UASSET_UMG_WIDGET_HOLDER_UNKNOWN == 0U ? 0 : 1;
}
