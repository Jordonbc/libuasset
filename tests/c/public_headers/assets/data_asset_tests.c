// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_asset.h>

int main(void) {
    uasset_data_asset* asset = NULL;
    uasset_data_asset_info info = {0};
    uasset_data_asset_release(asset);
    return info.struct_size == 0U ? 0 : 1;
}
