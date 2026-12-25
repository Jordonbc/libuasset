#include <libuasset/advanced/assets/data_asset.h>

int main(void) {
    lu_data_asset* asset = NULL;
    lu_data_asset_info info = {0};
    lu_data_asset_release(asset);
    return info.struct_size == 0U ? 0 : 1;
}
