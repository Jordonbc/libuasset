// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/asset_registry.h>

int main(void) {
    uint8_t used_in_game = 1U;
    const uasset_status status = uasset_package_get_asset_registry_effective_used_in_game(
        NULL, UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME, 0U, &used_in_game, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && used_in_game == 1U ? 0 : 1;
}
