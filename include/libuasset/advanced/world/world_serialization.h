#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_SERIALIZATION_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_SERIALIZATION_H

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/world/world_composition.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Encodes a complete current-layout WorldTileInfo section for a package.
 *
 * Uses the target package's stored FileVersionUE4 gate (only the fully
 * specified UE4=522 layout is accepted) and byte order. Older UE4 sub-gate
 * ordinals and the legacy FIntPoint/WorldCompositionTile3DOffset path are not
 * specified and are refused with an unsupported-operation diagnostic; newer
 * versions are refused as unsupported. PIE AbsolutePosition is not persisted
 * and is never emitted.
 *
 * info must have struct_size set to sizeof(uasset_world_tile_info). Its lod_count
 * must equal lod_count and lods entries must set struct_size to
 * sizeof(uasset_world_tile_lod_info). layer_name and parent_tile_package_name may
 * be NULL for canonical empty FStrings; otherwise they preserve ANSI/UTF-16
 * form and legacy empty encodings. info->present is metadata-only and ignored.
 * Counts and strings are validated against the package limits. Both outputs
 * remain unchanged on failure; release success with uasset_buffer_release. error
 * may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_world_tile_info(
    const uasset_package* package, const uasset_world_tile_info* info,
    const uasset_fstring_value* layer_name, const uasset_fstring_value* parent_tile_package_name,
    const uasset_world_tile_lod_info* lods, size_t lod_count, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Encodes one FWorldCompositionTile with explicit documented gate flags.
 *
 * flags bit 0 selects 3D Position (FIntVector) and bit 1 selects
 * bHideInTileView plus ParentTilePackageName. Other bits correspond to
 * unresolved older gate ordinals/layouts (specification U-006) and are
 * refused. Current UE4=522 uses flags=3; legacy 2D position uses flags without
 * bit 0. info must carry struct_size and matching lod_count; lods and lod_names
 * must provide their arrays when counts are non-zero. Without the hide/parent
 * gate a nonzero hide flag or non-empty parent string is refused rather than
 * silently dropped; without the 3D gate a nonzero Z is likewise refused.
 * Output uses the requested byte order, is an independent buffer released with
 * uasset_buffer_release, and both outputs remain unchanged on failure. error may
 * be NULL.
 */
UASSET_API uasset_status uasset_world_composition_tile_encode(
    uint8_t swapped, uint32_t flags, uasset_name_ref package_name,
    const uasset_world_tile_info_data* info, const uasset_fstring_value* layer_name,
    const uasset_fstring_value* parent_name, const uasset_world_tile_lod_info* lods,
    size_t lod_count, const uasset_name_ref* lod_names, size_t lod_name_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** One caller-supplied FWorldCompositionTile for array encoding. */
typedef struct uasset_world_composition_tile_desc {
    /** Size of this structure in bytes, set to sizeof(uasset_world_composition_tile_desc). */
    uint32_t struct_size;
    /** Reserved; must be zero. */
    uint32_t reserved;
    /** Stored PackageName FName reference. */
    uasset_name_ref package_name;
    /** Tile numeric/layer metadata; struct_size must be initialized. */
    uasset_world_tile_info_data info;
    /** Layer name FString; NULL means canonical empty. */
    const uasset_fstring_value* layer_name;
    /** Parent package name FString; NULL means canonical empty. */
    const uasset_fstring_value* parent_name;
    /** LOD entries when info.lod_count is nonzero. */
    const uasset_world_tile_lod_info* lods;
    /** Number of LOD entries; must equal info.lod_count when nonzero. */
    size_t lod_count;
    /** LOD package FName references. */
    const uasset_name_ref* lod_names;
    /** Number of LOD package names. */
    size_t lod_name_count;
} uasset_world_composition_tile_desc;

/**
 * Encodes the persisted UWorldComposition::Tiles array as bytes.
 *
 * The archive form is an int32 tile count followed by that many
 * FWorldCompositionTile records encoded under one documented gate mode
 * (flags=3 for current UE4=522). Each entry is composed from the same fields
 * as uasset_world_composition_tile_encode; descriptor arrays are borrowed for the
 * call. Unknown flag bits remain refused (specification U-006), and a zero
 * count with NULL tiles encodes the empty persisted array (4 bytes).
 *
 * This produces only the Tiles property value bytes; locating it inside a
 * package export and updating that export's property stream/tag Size is the
 * caller's job through uasset_package_replace_tagged_property. Output is an
 * independent buffer released with uasset_buffer_release; outputs remain unchanged
 * on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_world_composition_tiles_encode(
    uint8_t swapped, uint32_t flags, const uasset_world_composition_tile_desc* tiles,
    size_t tile_count, uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Encodes the current TArray ULevel Actors package-index array.
 *
 * Writes an int32 count followed by count int32 references. The legacy
 * TTransArray form is not specified for writing and is refused when
 * legacy_trans_array is nonzero. Counts use the documented standalone decoder
 * limits. Output is an independent buffer released with uasset_buffer_release;
 * outputs remain unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_level_native_actors_encode(
    uint8_t swapped, const int32_t* actor_refs, size_t actor_count, uint8_t legacy_trans_array,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Encodes FActorInstanceGuid as two consecutive 16-byte FGuids.
 *
 * guid_words must provide 8 words: ActorGuid A..D followed by ActorInstanceGuid
 * A..D. Output is 32 bytes in the requested byte order. Outputs remain
 * unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_actor_instance_guid_encode(uint8_t swapped,
                                                           const uint32_t* guid_words,
                                                           uint8_t** out_data, size_t* out_size,
                                                           uasset_error* error);

/**
 * Encodes ALevelInstance::LevelInstanceActorGuid as one 16-byte FGuid.
 *
 * guid_words must provide 4 words A..D. Output is 16 bytes in the requested
 * byte order. Outputs remain unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_level_instance_actor_guid_encode(uint8_t swapped,
                                                                 const uint32_t* guid_words,
                                                                 uint8_t** out_data,
                                                                 size_t* out_size,
                                                                 uasset_error* error);

/**
 * Encodes FDataLayerInstanceNames as a 4-byte generic bool plus TArray FName.
 *
 * flag must be 0 or 1; names must provide count FName references when count is
 * nonzero. Counts use the documented standalone decoder limits. Output is an
 * independent buffer released with uasset_buffer_release; outputs remain unchanged
 * on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_wp_data_layer_names_encode(uint8_t swapped, uint8_t flag,
                                                           const uasset_name_ref* names,
                                                           size_t count, uint8_t** out_data,
                                                           size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
