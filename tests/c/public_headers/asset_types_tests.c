#include <libuasset/libuasset_asset_types.h>

int main(void) {
    lu_asset_class_info info = {0};
    const lu_status status =
        lu_asset_classify_class_path("/Script/Engine.DataAsset", &info, NULL);
    return status == LU_OK && info.struct_size == sizeof(info) &&
                   info.family == LU_ASSET_FAMILY_DATA_ASSET
               ? 0
               : 1;
}
