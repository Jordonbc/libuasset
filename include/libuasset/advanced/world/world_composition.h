#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_COMPOSITION_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_COMPOSITION_H

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** World tile info gate flags for current UE4=522 layout. */
#define UASSET_WORLD_TILE_FLAG_HAS_3D_POSITION 0x1U
#define UASSET_WORLD_TILE_FLAG_HAS_HIDE_AND_PARENT 0x2U

/** Decoded FWorldCompositionTile view fields. */
typedef struct uasset_world_tile_info_data {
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
} uasset_world_tile_info_data;

/** Opaque decoded FWorldCompositionTile. */
typedef struct uasset_world_composition_tile uasset_world_composition_tile;

/**
 * Decodes FWorldCompositionTile (PackageName FName, FWorldTileInfo, LOD names).
 *
 * flags selects historical gates: bit 0 decodes 3D position (FIntVector)
 * instead of legacy FIntPoint with Z=0; bit 1 decodes hide bool plus parent
 * package FString. Current UE4=522 layout uses flags=3. FWorldTileInfo strings
 * are preserved through owned outputs; LOD package names are stored as raw
 * FName references. Older gate layouts with other fields are not guessed.
 */
UASSET_API uasset_status uasset_world_composition_tile_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                  uint32_t flags,
                                                  uasset_world_composition_tile** out_tile,
                                                  size_t* out_consumed, uasset_error* error);

/** Copies the decoded PackageName FName reference. */
UASSET_API uasset_status uasset_world_composition_tile_package_name(const uasset_world_composition_tile* tile,
                                                        uasset_name_ref* out_name, uasset_error* error);

/** Copies numeric FWorldTileInfo fields. */
UASSET_API uasset_status uasset_world_composition_tile_info(const uasset_world_composition_tile* tile,
                                                uasset_world_tile_info_data* out, uasset_error* error);

/**
 * Copies one decoded FWorldTileLodInfo entry into the shared metadata view.
 * Out unchanged on error.
 */
UASSET_API uasset_status uasset_world_composition_tile_get_lod_info(const uasset_world_composition_tile* tile,
                                                        uint32_t index, uasset_world_tile_lod_info* out,
                                                        uasset_error* error);

/** Copies the layer name string as UTF-8. */
UASSET_API uasset_status uasset_world_composition_tile_layer_name(const uasset_world_composition_tile* tile,
                                                      uasset_string* out_name, uasset_error* error);

/** Copies the parent tile package name string as UTF-8 (empty when absent). */
UASSET_API uasset_status uasset_world_composition_tile_parent_name(const uasset_world_composition_tile* tile,
                                                       uasset_string* out_name, uasset_error* error);

/** Returns the number of LOD package name FName references (0 for NULL). */
UASSET_API uint32_t uasset_world_composition_tile_lod_name_count(const uasset_world_composition_tile* tile);

/** Copies one LOD package name FName reference. */
UASSET_API uasset_status uasset_world_composition_tile_lod_name(const uasset_world_composition_tile* tile,
                                                    uint32_t index, uasset_name_ref* out_name,
                                                    uasset_error* error);

/** Releases a decoded FWorldCompositionTile. NULL is accepted. */
UASSET_API void uasset_world_composition_tile_release(uasset_world_composition_tile* tile);

/** Opaque decoded TArray<FWorldCompositionTile> archive list. */
typedef struct uasset_world_composition_tiles uasset_world_composition_tiles;

/**
 * Decodes a persisted World Composition tile array from a verified byte range.
 *
 * Accepts the archive form of `UWorldComposition::Tiles`: an int32 tile count
 * followed by that many `FWorldCompositionTile` records in the same gate mode
 * as `uasset_world_composition_tile_decode` (flags=3 for current UE4=522 layout).
 * This decodes caller-verified array bytes only; it does not locate the
 * `Tiles` field inside a package export or infer an undocumented native
 * `UWorldComposition` prefix. TilesStreaming is transient and not part of the
 * persisted array. Outputs are unchanged on failure. Release success with
 * `uasset_world_composition_tiles_release`.
 */
UASSET_API uasset_status uasset_world_composition_tiles_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uint32_t flags,
                                                   uasset_world_composition_tiles** out_tiles,
                                                   size_t* out_consumed, uasset_error* error);

/** Returns the decoded tile count (0 for NULL). */
UASSET_API uint32_t uasset_world_composition_tiles_count(const uasset_world_composition_tiles* tiles);

/**
 * Copies one decoded tile into a standalone handle.
 *
 * The returned handle is owned by the caller and released with
 * `uasset_world_composition_tile_release`. Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_world_composition_tiles_get_tile(const uasset_world_composition_tiles* tiles,
                                                     uint32_t index,
                                                     uasset_world_composition_tile** out_tile,
                                                     uasset_error* error);

/** Releases a decoded tile array. NULL is accepted. */
UASSET_API void uasset_world_composition_tiles_release(uasset_world_composition_tiles* tiles);

/**
 * Locates and decodes persisted `UWorldComposition::Tiles` from a package.
 *
 * Scans package exports for a unique export whose resolved class is
 * `/Script/Engine.WorldComposition`, reads its top-level tagged property frame
 * through the generic property-frame API, finds the top-level `Tiles`
 * ArrayProperty and decodes its exact stored value bytes with
 * `uasset_world_composition_tiles_decode`. The package must use the documented
 * current UE4=522 tile layout; older/unspecified tile gates are rejected rather
 * than guessed. Other properties, transient `TilesStreaming` fields and
 * native tail bytes remain opaque and unmodified. A missing `Tiles` property
 * produces an empty owned tile list. Output remains unchanged on error. Release
 * success with `uasset_world_composition_tiles_release`.
 */
UASSET_API uasset_status uasset_package_decode_world_composition_tiles(const uasset_package* package,
                                                           uasset_world_composition_tiles** out_tiles,
                                                           uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_COMPOSITION_H */
