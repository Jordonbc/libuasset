// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>

int main(void) {
    uasset_asset_class_info info = {0};
    const uasset_status status =
        uasset_asset_classify_class_path("/Script/Engine.DataAsset", &info, NULL);
    return status == UASSET_OK && info.struct_size == sizeof(info) &&
                   info.family == UASSET_ASSET_FAMILY_DATA_ASSET
               ? 0
               : 1;
}
