#ifndef LIBUASSET_LIBUASSET_WORLD_COMPOSITION_H
#define LIBUASSET_LIBUASSET_WORLD_COMPOSITION_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/** World tile info gate flags for current UE4=522 layout. */
#define LU_WORLD_TILE_FLAG_HAS_3D_POSITION 0x1U
#define LU_WORLD_TILE_FLAG_HAS_HIDE_AND_PARENT 0x2U

/** Decoded FWorldCompositionTile view fields. */
typedef struct lu_world_tile_info_data {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Tile position X. */
    int32_t position_x;
    /** Tile position Y. */
    int32_t position_y;
    /** Tile position Z (0 when legacy 2D position was decoded). */
    int32_t position_z;
    /** Six serialized 32-bit bounds floats. */
    float bounds[6];
    /** Layer reserved field 0. */
    int32_t layer_reserved0;
    /** Layer reserved X coordinate. */
    int32_t layer_reserved1_x;
    /** Layer reserved Y coordinate. */
    int32_t layer_reserved1_y;
    /** Layer streaming distance. */
    int32_t layer_streaming_distance;
    /** Draw order. */
    int32_t z_order;
    /** Number of FWorldTileLodInfo entries. */
    uint32_t lod_count;
    /** Nonzero when layer distance streaming is enabled. */
    uint8_t layer_distance_streaming_enabled;
    /** Nonzero when hidden in tile view (0 when gate absent). */
    uint8_t hide_in_tile_view;
    /** Nonzero when 3D position was decoded. */
    uint8_t has_3d_position;
    /** Reserved padding; zero. */
    uint8_t reserved;
} lu_world_tile_info_data;

/** Opaque decoded FWorldCompositionTile. */
typedef struct lu_world_composition_tile lu_world_composition_tile;

/**
 * Decodes FWorldCompositionTile (PackageName FName, FWorldTileInfo, LOD names).
 *
 * flags selects historical gates: bit 0 decodes 3D position (FIntVector)
 * instead of legacy FIntPoint with Z=0; bit 1 decodes hide bool plus parent
 * package FString. Current UE4=522 layout uses flags=3. FWorldTileInfo strings
 * are preserved through owned outputs; LOD package names are stored as raw
 * FName references. Older gate layouts with other fields are not guessed.
 */
LU_API lu_status lu_world_composition_tile_decode(uint8_t swapped, const uint8_t* data,
                                                  size_t size, uint32_t flags,
                                                  lu_world_composition_tile** out_tile,
                                                  size_t* out_consumed, lu_error* error);

/** Copies the decoded PackageName FName reference. */
LU_API lu_status lu_world_composition_tile_package_name(const lu_world_composition_tile* tile,
                                                        lu_name_ref* out_name, lu_error* error);

/** Copies numeric FWorldTileInfo fields. */
LU_API lu_status lu_world_composition_tile_info(const lu_world_composition_tile* tile,
                                                lu_world_tile_info_data* out, lu_error* error);

/** Copies the layer name string as UTF-8. */
LU_API lu_status lu_world_composition_tile_layer_name(const lu_world_composition_tile* tile,
                                                      lu_string* out_name, lu_error* error);

/** Copies the parent tile package name string as UTF-8 (empty when absent). */
LU_API lu_status lu_world_composition_tile_parent_name(const lu_world_composition_tile* tile,
                                                       lu_string* out_name, lu_error* error);

/** Copies one LOD package name FName reference. */
LU_API lu_status lu_world_composition_tile_lod_name(const lu_world_composition_tile* tile,
                                                    uint32_t index, lu_name_ref* out_name,
                                                    lu_error* error);

/** Releases a decoded FWorldCompositionTile. NULL is accepted. */
LU_API void lu_world_composition_tile_release(lu_world_composition_tile* tile);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_WORLD_COMPOSITION_H */
