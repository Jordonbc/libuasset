// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/audio_assets.h>
#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/advanced/assets/texture_readers.h>
#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/advanced/package/strip_data_flags.h>
#include <libuasset/advanced/property/core_struct.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void put_be16(uint8_t* out, size_t* at, uint16_t value) {
    out[(*at)++] = (uint8_t)(value >> 8U);
    out[(*at)++] = (uint8_t)(value & 0xFFU);
}

static void put_be32(uint8_t* out, size_t* at, uint32_t value) {
    out[(*at)++] = (uint8_t)(value >> 24U);
    out[(*at)++] = (uint8_t)(value >> 16U);
    out[(*at)++] = (uint8_t)(value >> 8U);
    out[(*at)++] = (uint8_t)(value & 0xFFU);
}

static void put_be64(uint8_t* out, size_t* at, uint64_t value) {
    for (unsigned int byte = 0U; byte < 8U; ++byte) {
        out[(*at)++] = (uint8_t)(value >> (56U - 8U * byte));
    }
}

static void patch_be32(uint8_t* out, size_t at, uint32_t value) {
    put_be32(out, &at, value);
}

static void put_be_f32(uint8_t* out, size_t* at, float value) {
    uint32_t bits = 0U;
    memcpy(&bits, &value, sizeof(bits));
    put_be32(out, at, bits);
}

static void put_fstring_ascii(uint8_t* out, size_t* at, const char* text) {
    const size_t length = strlen(text) + 1U;
    put_be32(out, at, (uint32_t)length);
    memcpy(out + *at, text, length);
    *at += length;
}

static void put_empty_fstring(uint8_t* out, size_t* at) {
    put_be32(out, at, 0U);
}

static void put_empty_engine_version(uint8_t* out, size_t* at) {
    memset(out + *at, 0, 10U);
    *at += 10U;
    put_empty_fstring(out, at);
}

/* Builds an independent minimal byte-swapped package with a name table and
 * world tile info section. All multibyte fields are big-endian. */
static uint8_t* build_swapped_package(size_t* out_size) {
    uint8_t* bytes = (uint8_t*)calloc(512U, 1U);
    if (bytes == NULL) {
        return NULL;
    }
    size_t at = 0U;
    put_be32(bytes, &at, 0x9E2A83C1U);  /* swapped package tag */
    put_be32(bytes, &at, (uint32_t)-9); /* LegacyFileVersion */
    put_be32(bytes, &at, 864U);         /* LegacyUE3Version */
    put_be32(bytes, &at, 522U);         /* FileVersionUE4 */
    put_be32(bytes, &at, 1018U);        /* FileVersionUE5 */
    put_be32(bytes, &at, 0U);           /* Licensee */
    at += 20U;                          /* SavedHash zeros */
    const size_t total_header_pos = at;
    put_be32(bytes, &at, 0U); /* TotalHeaderSize patched later */
    put_be32(bytes, &at, 0U); /* custom versions count */
    put_empty_fstring(bytes, &at);
    put_be32(bytes, &at, 0U); /* PackageFlags */
    put_be32(bytes, &at, 1U); /* NameCount */
    const size_t name_offset_pos = at;
    put_be32(bytes, &at, 0U); /* NameOffset patched later */
    put_be32(bytes, &at, 0U); /* SoftObjectPathsCount */
    put_be32(bytes, &at, 0U); /* SoftObjectPathsOffset */
    put_empty_fstring(bytes, &at);
    put_be32(bytes, &at, 0U); /* GatherableTextDataCount */
    put_be32(bytes, &at, 0U); /* GatherableTextDataOffset */
    put_be32(bytes, &at, 0U); /* ExportCount */
    put_be32(bytes, &at, 0U); /* ExportOffset */
    put_be32(bytes, &at, 0U); /* ImportCount */
    put_be32(bytes, &at, 0U); /* ImportOffset */
    put_be32(bytes, &at, 0U); /* CellExportCount */
    put_be32(bytes, &at, 0U); /* CellExportOffset */
    put_be32(bytes, &at, 0U); /* CellImportCount */
    put_be32(bytes, &at, 0U); /* CellImportOffset */
    put_be32(bytes, &at, 0U); /* MetaDataOffset */
    put_be32(bytes, &at, 0U); /* DependsOffset */
    put_be32(bytes, &at, 0U); /* SoftPackageReferencesCount */
    put_be32(bytes, &at, 0U); /* SoftPackageReferencesOffset */
    put_be32(bytes, &at, 0U); /* SearchableNamesOffset */
    put_be32(bytes, &at, 0U); /* ThumbnailTableOffset */
    put_be32(bytes, &at, 0U); /* ImportTypeHierarchiesCount */
    put_be32(bytes, &at, 0U); /* ImportTypeHierarchiesOffset */
    at += 16U;                /* PersistentGuid zeros */
    put_be32(bytes, &at, 1U); /* GenerationCount */
    put_be32(bytes, &at, 0U); /* Generation export count */
    put_be32(bytes, &at, 1U); /* Generation name count */
    put_empty_engine_version(bytes, &at);
    put_empty_engine_version(bytes, &at);
    put_be32(bytes, &at, 0U); /* CompressionFlags */
    put_be32(bytes, &at, 0U); /* CompressedChunks count */
    put_be32(bytes, &at, 0U); /* PackageSource */
    put_be32(bytes, &at, 0U); /* AdditionalPackagesToCook count */
    put_be32(bytes, &at, 0U); /* AssetRegistryDataOffset */
    put_be64(bytes, &at, 0U); /* BulkDataStartOffset */
    const size_t world_tile_offset_pos = at;
    put_be32(bytes, &at, 0U);           /* WorldTileInfoDataOffset patched later */
    put_be32(bytes, &at, 0U);           /* ChunkIDs count */
    put_be32(bytes, &at, (uint32_t)-1); /* PreloadDependencyCount */
    put_be32(bytes, &at, 0U);           /* PreloadDependencyOffset */
    put_be32(bytes, &at, 1U);           /* NamesReferencedFromExportDataCount */
    put_be64(bytes, &at, (uint64_t)-1); /* PayloadTocOffset */
    put_be32(bytes, &at, (uint32_t)-1); /* DataResourceOffset */

    const size_t name_offset = at;
    put_fstring_ascii(bytes, &at, "None");
    put_be16(bytes, &at, 0U); /* non-case-preserving hash */
    put_be16(bytes, &at, 0U); /* case-preserving hash */

    const size_t world_tile_offset = at;
    put_be32(bytes, &at, 1U); /* Position X */
    put_be32(bytes, &at, 2U); /* Position Y */
    put_be32(bytes, &at, 3U); /* Position Z */
    for (uint32_t bound = 0U; bound < 6U; ++bound) {
        put_be_f32(bytes, &at, (float)(bound + 1U));
    }
    put_fstring_ascii(bytes, &at, "L");
    put_be32(bytes, &at, 5U); /* layer reserved0 */
    put_be32(bytes, &at, 6U); /* layer reserved1 X */
    put_be32(bytes, &at, 7U); /* layer reserved1 Y */
    put_be32(bytes, &at, 8U); /* layer streaming distance */
    put_be32(bytes, &at, 1U); /* layer distance streaming enabled */
    put_be32(bytes, &at, 1U); /* hide in tile view */
    put_fstring_ascii(bytes, &at, "P");
    put_be32(bytes, &at, 1U);           /* LOD count */
    put_be32(bytes, &at, (uint32_t)-9); /* LOD relative distance */
    put_be_f32(bytes, &at, 1.5F);       /* LOD reserved0 */
    put_be_f32(bytes, &at, -2.5F);      /* LOD reserved1 */
    put_be32(bytes, &at, 11U);          /* LOD reserved2 */
    put_be32(bytes, &at, 12U);          /* LOD reserved3 */
    put_be32(bytes, &at, 13U);          /* ZOrder */

    const size_t total_header_size = at;
    patch_be32(bytes, total_header_pos, (uint32_t)total_header_size);
    patch_be32(bytes, name_offset_pos, (uint32_t)name_offset);
    patch_be32(bytes, world_tile_offset_pos, (uint32_t)world_tile_offset);
    put_be32(bytes, &at, 0x9E2A83C1U); /* swapped end tag */
    *out_size = at;
    return bytes;
}

static void test_swapped_section_readers(void) {
    size_t size = 0U;
    uint8_t* bytes = build_swapped_package(&size);
    CHECK(bytes != NULL);
    if (bytes == NULL) {
        return;
    }
    uasset_package* package = uasset_package_open_memory(bytes, size, NULL, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        CHECK(uasset_package_name_count(package) == 1U);
        uasset_string name = {0};
        CHECK(uasset_package_get_name(package, 0U, &name, NULL) == UASSET_OK && name.data != NULL &&
              name.length == 4U && memcmp(name.data, "None", 4U) == 0);
        uasset_string_release(&name);

        uasset_world_tile_info tile;
        memset(&tile, 0, sizeof(tile));
        uasset_string layer = {0};
        uasset_string parent = {0};
        CHECK(uasset_package_get_world_tile_info(package, &tile, &layer, &parent, NULL) ==
              UASSET_OK);
        CHECK(tile.present == 1U && tile.position_x == 1 && tile.position_y == 2 &&
              tile.position_z == 3 && tile.bounds[0] == 1.0F && tile.bounds[5] == 6.0F &&
              tile.layer_reserved0 == 5 && tile.layer_reserved1_x == 6 &&
              tile.layer_reserved1_y == 7 && tile.layer_streaming_distance == 8 &&
              tile.layer_distance_streaming_enabled == 1U && tile.hide_in_tile_view == 1U &&
              tile.lod_count == 1U && tile.z_order == 13);
        CHECK(layer.data != NULL && layer.length == 1U && layer.data[0] == 'L');
        CHECK(parent.data != NULL && parent.length == 1U && parent.data[0] == 'P');
        uasset_string_release(&layer);
        uasset_string_release(&parent);
        uasset_world_tile_lod_info lod;
        memset(&lod, 0, sizeof(lod));
        CHECK(uasset_package_get_world_tile_lod(package, 0U, &lod, NULL) == UASSET_OK);
        CHECK(lod.relative_streaming_distance == -9 && lod.reserved0 == 1.5F &&
              lod.reserved1 == -2.5F && lod.reserved2 == 11 && lod.reserved3 == 12);
        CHECK(uasset_package_get_world_tile_lod(package, 1U, &lod, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_package_release(package);
    }

    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package_inspection* inspection =
        uasset_package_inspection_open_memory(bytes, size, UASSET_INSPECTION_NAMES, NULL, &error);
    CHECK(inspection != NULL);
    if (inspection != NULL) {
        uasset_package_inspection_summary summary;
        memset(&summary, 0, sizeof(summary));
        CHECK(uasset_package_inspection_get_summary(inspection, &summary, NULL) == UASSET_OK);
        CHECK(summary.byte_swapped == 1U && summary.name_count == 1U &&
              summary.file_version_ue4 == 522 && summary.file_version_ue5 == 1018);
        uasset_string name = {0};
        CHECK(uasset_package_inspection_get_name(inspection, 0U, &name, NULL) == UASSET_OK &&
              name.data != NULL && name.length == 4U && memcmp(name.data, "None", 4U) == 0);
        uasset_string_release(&name);
        uasset_package_inspection_release(inspection);
    }
    free(bytes);
}

static void test_swapped_public_buffer_readers(void) {
    /* FBulkData/FBulkMetaResource swapped record. */
    uint8_t bulk[20] = {0};
    size_t at = 0U;
    put_be32(bulk, &at, 0x40U);
    put_be32(bulk, &at, 2U);
    put_be32(bulk, &at, 8U);
    put_be64(bulk, &at, 40U);
    uasset_bulk_record_info bulk_info;
    memset(&bulk_info, 0x5A, sizeof(bulk_info));
    size_t consumed = 99U;
    CHECK(uasset_bulk_record_decode(1U, bulk, sizeof(bulk), &bulk_info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == sizeof(bulk) && bulk_info.flags == 0x40U && bulk_info.element_count == 2 &&
          bulk_info.size_on_disk == 8 && bulk_info.offset == 40 &&
          bulk_info.placement == UASSET_BULK_PLACEMENT_INLINE);
    uasset_bulk_record_info bulk_sentinel = bulk_info;
    consumed = 77U;
    bulk_sentinel.offset = 1234;
    CHECK(uasset_bulk_record_decode(1U, bulk, 12U, &bulk_sentinel, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          bulk_sentinel.offset == 1234 && consumed == 77U);

    /* FEditorBulkData swapped prefix. */
    uint8_t editor[48] = {0};
    at = 0U;
    put_be32(editor, &at, 0x00000300U); /* Trailer | ReferencesWorkspaceDomain */
    put_be32(editor, &at, 0x11111111U);
    put_be32(editor, &at, 0x22222222U);
    put_be32(editor, &at, 0x33333333U);
    put_be32(editor, &at, 0x44444444U);
    for (uint8_t byte = 0U; byte < 20U; ++byte) {
        editor[at++] = (uint8_t)(byte + 1U);
    }
    put_be64(editor, &at, 123456U);
    uasset_editor_bulk_data_info editor_info;
    memset(&editor_info, 0, sizeof(editor_info));
    consumed = 0U;
    CHECK(uasset_editor_bulk_data_decode(1U, editor, sizeof(editor), &editor_info, &consumed,
                                         NULL) == UASSET_OK);
    CHECK(consumed == 48U && editor_info.flags == 0x00000300U &&
          editor_info.bulk_data_id_words[0] == 0x11111111U &&
          editor_info.bulk_data_id_words[3] == 0x44444444U &&
          editor_info.payload_content_id[0] == 1U && editor_info.payload_size == 123456 &&
          editor_info.has_offset_in_file == 0U && editor_info.references_workspace_domain == 1U &&
          editor_info.stored_in_package_trailer == 1U);
    uasset_editor_bulk_data_info editor_sentinel = editor_info;
    consumed = 66U;
    editor_sentinel.payload_size = 4444;
    CHECK(uasset_editor_bulk_data_decode(1U, editor, 47U, &editor_sentinel, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          editor_sentinel.payload_size == 4444 && consumed == 66U);

    /* FEditorBulkData swapped placement classification. */
    uint8_t editor_placement[48] = {0};
    at = 0U;
    put_be32(editor_placement, &at, 0x00000200U); /* StoredInPackageTrailer */
    put_be32(editor_placement, &at, 0x01020304U);
    put_be32(editor_placement, &at, 0x11121314U);
    put_be32(editor_placement, &at, 0x21222324U);
    put_be32(editor_placement, &at, 0x31323334U);
    memset(editor_placement + at, 0x5A, 20U);
    at += 20U;
    put_be64(editor_placement, &at, 42U);
    uasset_editor_bulk_placement_info placement_info;
    memset(&placement_info, 0, sizeof(placement_info));
    consumed = 0U;
    CHECK(uasset_editor_bulk_classify(1U, editor_placement, sizeof(editor_placement), 48U,
                                      &placement_info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 48U && placement_info.flags == 0x00000200U &&
          placement_info.branch == UASSET_EDITOR_BULK_BRANCH_TRAILER &&
          placement_info.has_offset_in_file == 0U && placement_info.payload_size == 42 &&
          placement_info.requires_trailer_lookup == 1U &&
          placement_info.requires_external_source == 1U);
    uasset_editor_bulk_placement_info placement_sentinel = placement_info;
    placement_sentinel.payload_size = 7777;
    consumed = 88U;
    CHECK(uasset_editor_bulk_classify(1U, editor_placement, 47U, 48U, &placement_sentinel,
                                      &consumed, NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          placement_sentinel.payload_size == 7777 && consumed == 88U);

    /* Legacy compressed bulk framing v2 swapped. */
    uint8_t framing[43] = {0};
    at = 0U;
    put_be64(framing, &at, 0x222222229E2A83C1ULL);
    put_be64(framing, &at, 65536ULL);
    put_be32(framing, &at, 5U);
    put_be32(framing, &at, 0U);
    put_be64(framing, &at, 100ULL);
    put_be64(framing, &at, 12345ULL);
    framing[at++] = 1U;
    framing[at++] = 2U;
    framing[at++] = 3U;
    uasset_bulk_compressed_framing_info framing_info;
    memset(&framing_info, 0, sizeof(framing_info));
    CHECK(uasset_bulk_compressed_framing_decode(1U, framing, sizeof(framing), &framing_info,
                                                NULL) == UASSET_OK);
    CHECK(framing_info.format == UASSET_BULK_COMPRESSED_FORMAT_V2 &&
          framing_info.chunk_size == 65536 && framing_info.compressor_name.index == 5 &&
          framing_info.summary_compressed_size == 100 &&
          framing_info.summary_uncompressed_size == 12345 &&
          framing_info.opaque_tail_offset == 40U && framing_info.opaque_tail_size == 3U);
    uasset_bulk_compressed_framing_info framing_sentinel = framing_info;
    framing_sentinel.chunk_size = 777;
    CHECK(uasset_bulk_compressed_framing_decode(1U, framing, 20U, &framing_sentinel, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          framing_sentinel.chunk_size == 777);

    /* FGuid core struct swapped decode failure preservation. */
    uint8_t guid_bytes[16] = {0};
    at = 0U;
    put_be32(guid_bytes, &at, 1U);
    put_be32(guid_bytes, &at, 2U);
    put_be32(guid_bytes, &at, 3U);
    put_be32(guid_bytes, &at, 4U);
    uasset_core_struct_value guid;
    memset(&guid, 0, sizeof(guid));
    CHECK(uasset_core_struct_decode(UASSET_CORE_GUID, 1U, guid_bytes, sizeof(guid_bytes), &guid,
                                    NULL) == UASSET_OK);
    CHECK(guid.kind == UASSET_CORE_GUID && guid.value.guid_words[0] == 1U &&
          guid.value.guid_words[3] == 4U);
    uasset_core_struct_value guid_sentinel = guid;
    guid_sentinel.value.guid_words[0] = 999U;
    CHECK(uasset_core_struct_decode(UASSET_CORE_GUID, 1U, guid_bytes, 12U, &guid_sentinel, NULL) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          guid_sentinel.value.guid_words[0] == 999U);

    /* UAssetImportData JSON FString swapped. */
    uint8_t json[32] = {0};
    at = 0U;
    put_fstring_ascii(json, &at, "JSON");
    uasset_string json_out = {0};
    consumed = 0U;
    CHECK(uasset_asset_import_data_decode(1U, json, at, 1U, &json_out, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 9U && json_out.data != NULL && json_out.length == 4U &&
          memcmp(json_out.data, "JSON", 4U) == 0);
    uasset_string_release(&json_out);
    char sentinel_text[] = "keep";
    uasset_string json_sentinel = {sentinel_text, 4U};
    consumed = 55U;
    CHECK(uasset_asset_import_data_decode(1U, json, 6U, 1U, &json_sentinel, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          json_sentinel.data == sentinel_text && json_sentinel.length == 4U && consumed == 55U);

    /* UMaterial shader-map length-delimited framing swapped. */
    uint8_t maps[32] = {0};
    at = 0U;
    put_be32(maps, &at, 2U);
    put_be32(maps, &at, 3U);
    maps[at++] = 'A';
    maps[at++] = 'B';
    maps[at++] = 'C';
    put_be32(maps, &at, 2U);
    maps[at++] = 'D';
    maps[at++] = 'E';
    uasset_byte_range blocks[2];
    memset(blocks, 0, sizeof(blocks));
    uint32_t block_count = 0U;
    uint64_t map_consumed = 0U;
    CHECK(uasset_material_shader_maps_decode(1U, maps, at, blocks, 2U, &block_count, &map_consumed,
                                             NULL) == UASSET_OK);
    CHECK(block_count == 2U && map_consumed == at && blocks[0].offset == 8U &&
          blocks[0].size == 3U && blocks[1].offset == 15U && blocks[1].size == 2U);
    uint32_t blocks_sentinel = block_count;
    block_count = 999U;
    map_consumed = 888U;
    CHECK(uasset_material_shader_maps_decode(1U, maps, 3U, blocks, 2U, &block_count, &map_consumed,
                                             NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          block_count == 999U && map_consumed == 888U);

    /* FExpressionInput material-input swapped prefix. */
    uint8_t expr[64] = {0};
    at = 0U;
    put_be32(expr, &at, (uint32_t)-2);
    put_be32(expr, &at, 3U);
    put_be32(expr, &at, 7U); /* InputName index */
    put_be32(expr, &at, 1U); /* InputName number */
    put_be32(expr, &at, 0x11U);
    put_be32(expr, &at, 0x22U);
    put_be32(expr, &at, 0x33U);
    put_be32(expr, &at, 0x44U);
    put_be32(expr, &at, 0x55U);
    put_be32(expr, &at, 1U); /* UseConstant true */
    uasset_expression_input_info expr_info;
    memset(&expr_info, 0, sizeof(expr_info));
    size_t expr_consumed = 0U;
    CHECK(uasset_expression_input_decode(1U, expr, at, 1U, 1U, &expr_info, &expr_consumed, NULL) ==
          UASSET_OK);
    CHECK(expr_consumed == at && expr_info.expression_ref == -2 && expr_info.output_index == 3 &&
          expr_info.has_input_name == 1U && expr_info.input_name_index == 7 &&
          expr_info.input_name_number == 1 && expr_info.mask == 0x11 && expr_info.mask_r == 0x22 &&
          expr_info.mask_g == 0x33 && expr_info.mask_b == 0x44 && expr_info.mask_a == 0x55 &&
          expr_info.has_use_constant == 1U && expr_info.use_constant == 1U &&
          expr_info.opaque_tail_offset == at);
    uasset_expression_input_info expr_sentinel = expr_info;
    expr_sentinel.expression_ref = 1234;
    expr_consumed = 44U;
    CHECK(uasset_expression_input_decode(1U, expr, at - 1U, 1U, 1U, &expr_sentinel, &expr_consumed,
                                         NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          expr_sentinel.expression_ref == 1234 && expr_consumed == 44U);

    /* UTexture2D swapped bCooked and bSerializeMipData. */
    uint8_t texture[16] = {0};
    texture[0] = 0x07U;
    texture[1] = 0x00U;
    at = 2U;
    put_be32(texture, &at, 1U);
    put_be32(texture, &at, 0U);
    uasset_texture2d_native_info texture_info;
    memset(&texture_info, 0, sizeof(texture_info));
    size_t texture_consumed = 0U;
    CHECK(uasset_texture2d_native_decode(1U, texture, 10U, 0U, &texture_info, &texture_consumed,
                                         NULL) == UASSET_OK);
    CHECK(texture_consumed == 10U && texture_info.b_cooked == 1U &&
          texture_info.has_cooked_branch == 1U && texture_info.serialize_mip_data == 0U &&
          texture_info.cooked_platform_block_offset == 10U);
    uasset_texture2d_native_info texture_sentinel = texture_info;
    texture_sentinel.b_cooked = 0U;
    texture_consumed = 33U;
    texture[6] = 0x00U;
    texture[7] = 0x00U;
    texture[8] = 0x00U;
    texture[9] = 0x02U; /* invalid generic bool */
    CHECK(uasset_texture2d_native_decode(1U, texture, 10U, 0U, &texture_sentinel, &texture_consumed,
                                         NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          texture_sentinel.b_cooked == 0U && texture_consumed == 33U);

    /* UStaticMesh swapped bCooked/refs/GUID. */
    uint8_t mesh[40] = {0};
    mesh[0] = 0x02U;
    mesh[1] = 0x01U;
    at = 2U;
    put_be32(mesh, &at, 1U);
    put_be32(mesh, &at, (uint32_t)-3);
    put_be32(mesh, &at, 4U);
    put_be32(mesh, &at, 0xA1A2A3A4U);
    put_be32(mesh, &at, 0xB1B2B3B4U);
    put_be32(mesh, &at, 0xC1C2C3C4U);
    put_be32(mesh, &at, 0xD1D2D3D4U);
    uasset_static_mesh_prefix_info mesh_info;
    memset(&mesh_info, 0, sizeof(mesh_info));
    size_t mesh_consumed = 0U;
    CHECK(uasset_static_mesh_prefix_decode(1U, mesh, at, 1U, &mesh_info, &mesh_consumed, NULL) ==
          UASSET_OK);
    CHECK(mesh_consumed == at && mesh_info.b_cooked == 1U && mesh_info.body_setup_ref == -3 &&
          mesh_info.has_nav_collision_ref == 1U && mesh_info.nav_collision_ref == 4 &&
          mesh_info.lighting_guid_words[0] == 0xA1A2A3A4U &&
          mesh_info.lighting_guid_words[3] == 0xD1D2D3D4U);
    uasset_static_mesh_prefix_info mesh_sentinel = mesh_info;
    mesh_sentinel.b_cooked = 0U;
    mesh_consumed = 12U;
    CHECK(uasset_static_mesh_prefix_decode(1U, mesh, at - 1U, 1U, &mesh_sentinel, &mesh_consumed,
                                           NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          mesh_sentinel.b_cooked == 0U && mesh_consumed == 12U);

    /* USoundWave swapped flags and legacy compression FName. */
    uint8_t sound[32] = {0};
    at = 0U;
    put_be32(sound, &at, 0x0000001BU); /* cooked | owner | loading=6 */
    put_be32(sound, &at, 5U);
    put_be32(sound, &at, 2U);
    uasset_sound_wave_prefix_info sound_info;
    memset(&sound_info, 0, sizeof(sound_info));
    size_t sound_consumed = 0U;
    CHECK(uasset_sound_wave_prefix_decode(1U, sound, at, 1U, &sound_info, &sound_consumed, NULL) ==
          UASSET_OK);
    CHECK(sound_consumed == at && sound_info.flags == 0x1BU && sound_info.is_cooked == 1U &&
          sound_info.has_owner_loading_behavior == 1U && sound_info.loading_behavior == 6U &&
          sound_info.has_legacy_compression_name == 1U &&
          sound_info.legacy_compression_index == 5 && sound_info.legacy_compression_number == 2);
    uasset_sound_wave_prefix_info sound_sentinel = sound_info;
    sound_sentinel.flags = 77U;
    sound_consumed = 22U;
    CHECK(uasset_sound_wave_prefix_decode(1U, sound, 6U, 1U, &sound_sentinel, &sound_consumed,
                                          NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          sound_sentinel.flags == 77U && sound_consumed == 22U);

    /* USoundCue swapped graph reference. */
    uint8_t cue[8] = {0};
    cue[0] = 0x01U;
    cue[1] = 0x02U;
    at = 2U;
    put_be32(cue, &at, (uint32_t)-5);
    uasset_sound_cue_prefix_info cue_info;
    memset(&cue_info, 0, sizeof(cue_info));
    size_t cue_consumed = 0U;
    CHECK(uasset_sound_cue_prefix_decode(1U, cue, sizeof(cue), 1U, &cue_info, &cue_consumed,
                                         NULL) == UASSET_OK);
    CHECK(cue_consumed == 6U && cue_info.has_strip_and_graph == 1U &&
          cue_info.sound_cue_graph_ref == -5 && cue_info.opaque_tail_offset == 6U);
    uasset_sound_cue_prefix_info cue_sentinel = cue_info;
    cue_sentinel.sound_cue_graph_ref = 88;
    cue_consumed = 44U;
    CHECK(uasset_sound_cue_prefix_decode(1U, cue, 4U, 1U, &cue_sentinel, &cue_consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          cue_sentinel.sound_cue_graph_ref == 88 && cue_consumed == 44U);

    /* UMaterial gated booleans and legacy FColor word swapped. */
    uint8_t bool_buf[4] = {0, 0, 0, 1};
    uasset_material_force_nanite_usage_info nanite_info;
    memset(&nanite_info, 0, sizeof(nanite_info));
    size_t nanite_consumed = 0U;
    CHECK(uasset_material_force_nanite_usage_decode(1U, bool_buf, sizeof(bool_buf), 1U,
                                                    &nanite_info, &nanite_consumed,
                                                    NULL) == UASSET_OK);
    CHECK(nanite_consumed == 4U && nanite_info.has_field == 1U &&
          nanite_info.force_nanite_usage == 1U && nanite_info.opaque_tail_offset == 4U);
    uint8_t color_buf[4] = {0x11U, 0x22U, 0x33U, 0x44U};
    uasset_material_expression_legacy_color_info color_info;
    memset(&color_info, 0, sizeof(color_info));
    size_t color_consumed = 0U;
    CHECK(uasset_material_expression_legacy_color_decode(1U, color_buf, sizeof(color_buf), 1U,
                                                         &color_info, &color_consumed,
                                                         NULL) == UASSET_OK);
    CHECK(color_consumed == 4U && color_info.has_color_constant == 1U &&
          color_info.color_word == 0x11223344U && color_info.opaque_tail_offset == 4U);
    uasset_material_instance_prefix_info instance_info;
    memset(&instance_info, 0, sizeof(instance_info));
    size_t instance_consumed = 0U;
    CHECK(uasset_material_instance_prefix_decode(1U, bool_buf, sizeof(bool_buf), 1U, &instance_info,
                                                 &instance_consumed, NULL) == UASSET_OK);
    CHECK(instance_consumed == 4U && instance_info.has_saved_cached_data == 1U &&
          instance_info.saved_cached_data == 1U && instance_info.has_opaque_cached_data == 1U &&
          instance_info.opaque_tail_offset == 4U);
    uasset_material_instance_prefix_info instance_sentinel = instance_info;
    instance_sentinel.saved_cached_data = 0U;
    instance_consumed = 66U;
    CHECK(uasset_material_instance_prefix_decode(1U, bool_buf, 3U, 1U, &instance_sentinel,
                                                 &instance_consumed,
                                                 NULL) == UASSET_ERROR_MALFORMED_STRUCTURE &&
          instance_sentinel.saved_cached_data == 0U && instance_consumed == 66U);

    /* Raw strip bytes unaffected by byte order. */
    uint8_t strip_bytes[2] = {0x87U, 0x15U};
    uasset_strip_data_flags strip;
    memset(&strip, 0, sizeof(strip));
    size_t strip_consumed = 0U;
    CHECK(uasset_strip_data_flags_decode(strip_bytes, sizeof(strip_bytes), &strip, &strip_consumed,
                                         NULL) == UASSET_OK);
    CHECK(strip_consumed == 2U && strip.global_strip_flags == 0x87U &&
          strip.class_strip_flags == 0x15U && strip.has_unknown_global_bits == 1U);
}

int main(void) {
    test_swapped_section_readers();
    test_swapped_public_buffer_readers();
    return GFailures == 0U ? 0 : 1;
}
