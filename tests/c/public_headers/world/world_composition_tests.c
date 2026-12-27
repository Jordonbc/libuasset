// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_composition.h>

int main(void) {
    uasset_world_composition_tile* tile = NULL;
    uasset_world_composition_tiles* tiles = NULL;
    uasset_world_composition_tile_release(tile);
    uasset_world_composition_tiles_release(tiles);
    return 0;
}
