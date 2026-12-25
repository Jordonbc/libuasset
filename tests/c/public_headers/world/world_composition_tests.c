#include <libuasset/advanced/world/world_composition.h>

int main(void) {
    lu_world_composition_tile* tile = NULL;
    lu_world_composition_tiles* tiles = NULL;
    lu_world_composition_tile_release(tile);
    lu_world_composition_tiles_release(tiles);
    return 0;
}
