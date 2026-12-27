// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/material_asset_readers.h>

int main(void) {
    uasset_material_force_nanite_usage_info info = {0};
    size_t consumed = 99U;
    const uasset_status status =
        uasset_material_force_nanite_usage_decode(0U, NULL, 0U, 0U, &info, &consumed, NULL);
    return status == UASSET_OK && consumed == 0U && info.struct_size == sizeof(info) ? 0 : 1;
}
