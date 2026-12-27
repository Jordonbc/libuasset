// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/static_mesh_reader.h>

int main(void) {
    uasset_static_mesh_native_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    const uasset_status status = uasset_static_mesh_native_validate_uncooked(&info, NULL);
    return status == UASSET_OK && info.struct_size == sizeof(info) ? 0 : 1;
}
