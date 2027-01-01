// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/name_types.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void le32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0U; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (8U * i));
}

static int string_equals(const uasset_string* value, const char* expected) {
    const size_t length = strlen(expected);
    return value->data != NULL && value->length == length &&
           memcmp(value->data, expected, length) == 0;
}

static void test_classification(void) {
    uasset_asset_class_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_asset_classify_class_path("/Script/Engine.DataTable", &info, NULL) == UASSET_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(info) &&
          info.family == UASSET_ASSET_FAMILY_DATA_TABLE && info.has_tagged_properties == 1U &&
          info.has_native_prefix == 1U && info.requires_schema == 1U &&
          info.has_opaque_native_block == 1U);
    CHECK(uasset_asset_classify_class_path("/Script/Engine.Texture2D", &info, NULL) == UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_TEXTURE2D && info.reject_if_cooked == 1U);
    CHECK(uasset_asset_classify_class_path("/Script/Engine.MaterialExpression", &info, NULL) ==
          UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_MATERIAL_EXPRESSION && info.has_native_prefix == 0U);
    CHECK(uasset_asset_classify_class_path("/Script/Engine.PrimaryDataAsset", &info, NULL) ==
          UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_PRIMARY_DATA_ASSET && info.has_native_prefix == 0U);
    CHECK(uasset_asset_classify_class_path("/Script/Engine.SoundWave", &info, NULL) == UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_SOUND_WAVE && info.reject_if_cooked == 1U);
    CHECK(uasset_asset_classify_class_path("/Script/UMG.UserWidget", &info, NULL) == UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_USER_WIDGET);
    CHECK(uasset_asset_classify_class_path("/Script/EnhancedInput.InputAction", &info, NULL) ==
          UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_INPUT_ACTION);
    CHECK(uasset_asset_classify_class_path("/Script/Niagara.NiagaraSystem", &info, NULL) ==
          UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_NIAGARA && info.has_opaque_native_block == 1U);
    CHECK(uasset_asset_classify_class_path("/Script/Game.CustomThing", &info, NULL) == UASSET_OK);
    CHECK(info.family == UASSET_ASSET_FAMILY_UNKNOWN && info.has_tagged_properties == 0U);
    CHECK(uasset_asset_classify_class_path(NULL, &info, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_asset_classify_class_path("/Script/Engine.World", NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_import_data(void) {
    const char* json = "{\"a\":1}";
    uint8_t bytes[32] = {0};
    le32(bytes, (uint32_t)(strlen(json) + 1U));
    memcpy(bytes + 4U, json, strlen(json));
    bytes[4U + strlen(json)] = 0U;
    uasset_string out = {0};
    size_t consumed = 99U;
    CHECK(uasset_asset_import_data_decode(0U, bytes, sizeof(bytes), 1U, &out, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 4U + strlen(json) + 1U && string_equals(&out, json));
    uasset_string_release(&out);

    consumed = 99U;
    CHECK(uasset_asset_import_data_decode(0U, bytes, sizeof(bytes), 0U, &out, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 0U && string_equals(&out, ""));
    uasset_string_release(&out);
    CHECK(uasset_asset_import_data_decode(0U, bytes, 3U, 1U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_material_and_expression(void) {
    uint8_t maps[64] = {0};
    size_t pos = 0U;
    le32(maps + pos, 2U);
    pos += 4U;
    le32(maps + pos, 3U);
    pos += 4U;
    memcpy(maps + pos, "abc", 3U);
    pos += 3U;
    le32(maps + pos, 2U);
    pos += 4U;
    memcpy(maps + pos, "de", 2U);
    pos += 2U;
    uasset_byte_range ranges[2] = {{0, 0}, {0, 0}};
    uint32_t count = 0U;
    uint64_t consumed = 99U;
    CHECK(uasset_material_shader_maps_decode(0U, maps, pos, ranges, 2U, &count, &consumed, NULL) ==
          UASSET_OK);
    CHECK(count == 2U && consumed == pos);
    CHECK(ranges[0].offset == 8U && ranges[0].size == 3U && ranges[1].offset == 15U &&
          ranges[1].size == 2U);
    CHECK(uasset_material_shader_maps_decode(0U, maps, pos, NULL, 0U, &count, &consumed, NULL) ==
          UASSET_OK);
    CHECK(count == 2U && consumed == pos);
    /* Truncated block length is malformed. */
    uint8_t bad[8] = {0};
    le32(bad, 1U);
    le32(bad + 4U, 5U);
    CHECK(uasset_material_shader_maps_decode(0U, bad, sizeof(bad), NULL, 0U, &count, &consumed,
                                             NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    uint8_t negative[4] = {0};
    le32(negative, 0xFFFFFFFFU);
    CHECK(uasset_material_shader_maps_decode(0U, negative, sizeof(negative), NULL, 0U, &count,
                                             &consumed, NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);

    uint8_t input[40] = {0};
    size_t input_pos = 0U;
    le32(input + input_pos, 5U);
    input_pos += 4U;
    le32(input + input_pos, 2U);
    input_pos += 4U;
    le32(input + input_pos, 7U);
    input_pos += 4U;
    le32(input + input_pos, 0U);
    input_pos += 4U;
    for (uint32_t mask = 1U; mask <= 5U; ++mask) {
        le32(input + input_pos, mask);
        input_pos += 4U;
    }
    le32(input + input_pos, 1U); /* material-input UseConstant true */
    input_pos += 4U;
    uasset_expression_input_info info;
    memset(&info, 0, sizeof(info));
    size_t input_consumed = 0U;
    CHECK(uasset_expression_input_decode(0U, input, input_pos, 1U, 1U, &info, &input_consumed,
                                         NULL) == UASSET_OK);
    CHECK(input_consumed == 40U && info.expression_ref == 5 && info.output_index == 2 &&
          info.has_input_name == 1U && info.has_use_constant == 1U && info.use_constant == 1U &&
          info.input_name_index == 7 && info.input_name_number == 0 && info.mask == 1 &&
          info.mask_a == 5 && info.opaque_tail_offset == 40U);
    le32(input + 36U, 0U); /* material-input UseConstant false */
    memset(&info, 0, sizeof(info));
    CHECK(uasset_expression_input_decode(0U, input, input_pos, 1U, 1U, &info, &input_consumed,
                                         NULL) == UASSET_OK);
    CHECK(input_consumed == 40U && info.has_use_constant == 1U && info.use_constant == 0U &&
          info.opaque_tail_offset == 40U);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_expression_input_decode(0U, input, input_pos, 1U, 0U, &info, &input_consumed,
                                         NULL) == UASSET_OK);
    CHECK(input_consumed == 36U && info.has_input_name == 1U && info.has_use_constant == 0U &&
          info.use_constant == 0U && info.opaque_tail_offset == 36U);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_expression_input_decode(0U, input, input_pos, 0U, 0U, &info, &input_consumed,
                                         NULL) == UASSET_OK);
    CHECK(input_consumed == 28U && info.has_input_name == 0U && info.has_use_constant == 0U &&
          info.opaque_tail_offset == 28U);
    le32(input + 36U, 2U); /* invalid generic bool */
    CHECK(uasset_expression_input_decode(0U, input, input_pos, 1U, 1U, &info, &input_consumed,
                                         NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_expression_input_decode(0U, input, 39U, 1U, 1U, &info, &input_consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_expression_input_decode(0U, input, 7U, 0U, 0U, &info, &input_consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    uint8_t material_only[32] = {0};
    le32(material_only + 0U, 9U);
    le32(material_only + 4U, 1U);
    le32(material_only + 8U, 2U);
    le32(material_only + 12U, 3U);
    le32(material_only + 16U, 4U);
    le32(material_only + 20U, 5U);
    le32(material_only + 24U, 6U);
    le32(material_only + 28U, 1U);
    memset(&info, 0, sizeof(info));
    CHECK(uasset_expression_input_decode(0U, material_only, sizeof(material_only), 0U, 1U, &info,
                                         &input_consumed, NULL) == UASSET_OK);
    CHECK(input_consumed == 32U && info.expression_ref == 9 && info.output_index == 1 &&
          info.has_input_name == 0U && info.has_use_constant == 1U && info.use_constant == 1U &&
          info.mask == 2 && info.mask_r == 3 && info.mask_g == 4 && info.mask_b == 5 &&
          info.mask_a == 6 && info.opaque_tail_offset == 32U);
}

static void test_texture_and_sound(void) {
    uint8_t cooked[6] = {0x01U, 0x82U, 1U, 0U, 0U, 0U};
    uasset_texture2d_prefix_info texture;
    memset(&texture, 0, sizeof(texture));
    size_t consumed = 0U;
    CHECK(uasset_texture2d_prefix_decode(0U, cooked, sizeof(cooked), &texture, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 6U && texture.global_strip_flags == 0x01U &&
          texture.class_strip_flags == 0x82U && texture.b_cooked == 1U &&
          texture.has_cooked_platform_block == 1U && texture.platform_block_offset == 6U);
    CHECK(uasset_texture2d_validate_uncooked(&texture, NULL) == UASSET_ERROR_UNSUPPORTED_COOKED);
    uint8_t uncooked[6] = {0U, 0U, 0U, 0U, 0U, 0U};
    CHECK(uasset_texture2d_prefix_decode(0U, uncooked, sizeof(uncooked), &texture, &consumed,
                                         NULL) == UASSET_OK);
    CHECK(texture.b_cooked == 0U &&
          uasset_texture2d_validate_uncooked(&texture, NULL) == UASSET_OK);
    CHECK(uasset_texture2d_prefix_decode(0U, uncooked, 5U, &texture, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_texture2d_validate_uncooked(NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);

    uint8_t sound[16] = {0};
    size_t sound_pos = 0U;
    le32(sound + sound_pos, 0x1U | 0x2U | (5U << 2U));
    sound_pos += 4U;
    le32(sound + sound_pos, 3U);
    sound_pos += 4U;
    le32(sound + sound_pos, 1U);
    sound_pos += 4U;
    uasset_sound_wave_prefix_info wave;
    memset(&wave, 0, sizeof(wave));
    CHECK(uasset_sound_wave_prefix_decode(0U, sound, sound_pos, 1U, &wave, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 12U && wave.flags == 0x17U && wave.is_cooked == 1U &&
          wave.has_owner_loading_behavior == 1U && wave.loading_behavior == 5U &&
          wave.has_legacy_compression_name == 1U && wave.legacy_compression_index == 3 &&
          wave.legacy_compression_number == 1 && wave.opaque_tail_offset == 12U);
    memset(&wave, 0, sizeof(wave));
    CHECK(uasset_sound_wave_prefix_decode(0U, sound, 4U, 0U, &wave, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 4U && wave.has_legacy_compression_name == 0U &&
          wave.opaque_tail_offset == 4U);
    CHECK(uasset_sound_wave_prefix_decode(0U, sound, 3U, 0U, &wave, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    uint8_t cue[8] = {0x02U, 0x02U, 0U, 0U, 0U, 0U, 0U, 0U};
    uasset_sound_cue_prefix_info cue_info;
    memset(&cue_info, 0, sizeof(cue_info));
    CHECK(uasset_sound_cue_prefix_decode(0U, cue, sizeof(cue), 1U, &cue_info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 6U && cue_info.has_strip_and_graph == 1U &&
          cue_info.global_strip_flags == 0x02U && cue_info.class_strip_flags == 0x02U &&
          cue_info.sound_cue_graph_ref == 0 && cue_info.opaque_tail_offset == 6U);
    cue[0] = 0x01U;
    memset(&cue_info, 0, sizeof(cue_info));
    CHECK(uasset_sound_cue_prefix_decode(0U, cue, sizeof(cue), 1U, &cue_info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 2U && cue_info.has_strip_and_graph == 0U &&
          cue_info.global_strip_flags == 0x01U && cue_info.sound_cue_graph_ref == 0 &&
          cue_info.opaque_tail_offset == 2U);
    cue[0] = 0x02U;
    memset(&cue_info, 0, sizeof(cue_info));
    CHECK(uasset_sound_cue_prefix_decode(0U, cue, sizeof(cue), 0U, &cue_info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 0U && cue_info.has_strip_and_graph == 0U);
    CHECK(uasset_sound_cue_prefix_decode(0U, cue, 5U, 1U, &cue_info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    uint8_t material[4] = {1U, 0U, 0U, 0U};
    uasset_material_interface_prefix_info material_info;
    memset(&material_info, 0, sizeof(material_info));
    CHECK(uasset_material_interface_prefix_decode(0U, material, sizeof(material), 1U,
                                                  &material_info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 4U && material_info.has_saved_cached_expression_data == 1U &&
          material_info.opaque_tail_offset == 4U);
    memset(&material_info, 0, sizeof(material_info));
    CHECK(uasset_material_interface_prefix_decode(0U, material, sizeof(material), 0U,
                                                  &material_info, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 0U && material_info.opaque_tail_offset == 0U);
    CHECK(uasset_material_interface_prefix_decode(0U, material, 3U, 1U, &material_info, &consumed,
                                                  NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);

    uint8_t mesh[32] = {0};
    size_t mesh_pos = 0U;
    mesh[mesh_pos++] = 0x04U;
    mesh[mesh_pos++] = 0x08U;
    le32(mesh + mesh_pos, 1U); /* bCooked true */
    mesh_pos += 4U;
    le32(mesh + mesh_pos, 0xFFFFFFFFU); /* BodySetup */
    mesh_pos += 4U;
    le32(mesh + mesh_pos, 0xFFFFFFFFU); /* NavCollision */
    mesh_pos += 4U;
    le32(mesh + mesh_pos, 0x11U);
    mesh_pos += 4U;
    le32(mesh + mesh_pos, 0x22U);
    mesh_pos += 4U;
    le32(mesh + mesh_pos, 0x33U);
    mesh_pos += 4U;
    le32(mesh + mesh_pos, 0x44U);
    mesh_pos += 4U;
    uasset_static_mesh_prefix_info mesh_info;
    memset(&mesh_info, 0, sizeof(mesh_info));
    CHECK(uasset_static_mesh_prefix_decode(0U, mesh, mesh_pos, 1U, &mesh_info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 30U && mesh_info.b_cooked == 1U && mesh_info.has_nav_collision_ref == 1U &&
          mesh_info.body_setup_ref == -1 && mesh_info.nav_collision_ref == -1 &&
          mesh_info.lighting_guid_words[0] == 0x11U && mesh_info.lighting_guid_words[3] == 0x44U &&
          mesh_info.opaque_tail_offset == 30U);
    memset(&mesh_info, 0, sizeof(mesh_info));
    CHECK(uasset_static_mesh_prefix_decode(0U, mesh, 26U, 0U, &mesh_info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 26U && mesh_info.has_nav_collision_ref == 0U);
    CHECK(uasset_static_mesh_prefix_decode(0U, mesh, 10U, 0U, &mesh_info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_anim_header(void) {
    uint8_t bytes[128] = {0};
    size_t pos = 0U;
    le32(bytes + pos, 100U); /* CompressedRawDataSize */
    pos += 4U;
    le32(bytes + pos, 1U); /* track map count */
    pos += 4U;
    le32(bytes + pos, 2U); /* TrackIndex */
    pos += 4U;
    le32(bytes + pos, 3U); /* BoneTreeIndex */
    pos += 4U;
    le32(bytes + pos, 2U); /* curve count */
    pos += 4U;
    le32(bytes + pos, 7U); /* "curve1" 6 chars + NUL */
    pos += 4U;
    memcpy(bytes + pos, "curve1", 6U);
    pos += 6U;
    bytes[pos++] = 0U;
    le32(bytes + pos, 3U); /* "c2" 2 chars + NUL */
    pos += 4U;
    memcpy(bytes + pos, "c2", 2U);
    pos += 2U;
    bytes[pos++] = 0U;
    le32(bytes + pos, 8U); /* NumBytes */
    pos += 4U;
    const size_t header_end = pos;
    memcpy(bytes + pos, "12345678", 8U);
    pos += 8U;
    uasset_anim_compressed_header_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_anim_compressed_header_decode(0U, bytes, pos, 1U, 0U, &info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == header_end && info.compressed_raw_data_size == 100 &&
          info.track_map_count == 1U && info.curve_count == 2U && info.num_bytes == 8 &&
          info.curve_name_storage == UASSET_CURVE_NAME_STORAGE_DDC_FSTRING &&
          info.track_map_offset == 8U && info.track_map_size == 8U &&
          info.curve_names_offset == 16U && info.curve_names_size == 22U &&
          info.header_end_offset == header_end && info.byte_stream_offset == header_end &&
          info.has_bulk_data_flag == 0U && info.uses_bulk_data_for_load == 0U);

    uint8_t indexed[64] = {0};
    size_t indexed_pos = 0U;
    le32(indexed + indexed_pos, 50U); /* CompressedRawDataSize */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 1U); /* track map count */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 2U); /* TrackIndex */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 3U); /* BoneTreeIndex */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 2U); /* curve count */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 4U); /* FName index 4 */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 0U); /* FName number 0 */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 5U); /* FName index 5 */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 6U); /* FName number 6 */
    indexed_pos += 4U;
    le32(indexed + indexed_pos, 4U); /* NumBytes */
    indexed_pos += 4U;
    const size_t indexed_header_end = indexed_pos;
    memcpy(indexed + indexed_pos, "abcd", 4U);
    indexed_pos += 4U;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_anim_compressed_header_decode(0U, indexed, indexed_pos, 0U, 0U, &info, &consumed,
                                               NULL) == UASSET_OK);
    CHECK(consumed == indexed_header_end && info.compressed_raw_data_size == 50 &&
          info.track_map_count == 1U && info.curve_count == 2U && info.num_bytes == 4 &&
          info.curve_name_storage == UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME &&
          info.track_map_offset == 8U && info.track_map_size == 8U &&
          info.curve_names_offset == 16U && info.curve_names_size == 20U &&
          info.header_end_offset == indexed_header_end &&
          info.byte_stream_offset == indexed_header_end && info.has_bulk_data_flag == 0U &&
          info.uses_bulk_data_for_load == 0U);
    CHECK(uasset_anim_compressed_header_decode(0U, indexed, indexed_header_end - 5U, 0U, 0U, &info,
                                               &consumed,
                                               NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    /* Bulk-data flag path with true flag and an inline FByteBulkData record. */
    le32(bytes + header_end, 1U);
    size_t bulk_pos = header_end + 4U;
    le32(bytes + bulk_pos, 0x40U); /* ForceInlinePayload */
    bulk_pos += 4U;
    le32(bytes + bulk_pos, 8U); /* ElementCount */
    bulk_pos += 4U;
    le32(bytes + bulk_pos, 8U); /* SizeOnDisk */
    bulk_pos += 4U;
    bulk_pos += 8U; /* Offset int64 zero */
    pos = bulk_pos + 8U;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_anim_compressed_header_decode(0U, bytes, pos, 1U, 1U, &info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == header_end + 4U && info.has_bulk_data_flag == 1U &&
          info.uses_bulk_data_for_load == 1U && info.byte_stream_offset == 0U);
    CHECK(info.has_bulk_record == 1U && info.bulk_record_offset == header_end + 4U &&
          info.bulk_record_size == 20U &&
          info.bulk_record.struct_size == sizeof(info.bulk_record) &&
          info.bulk_record.flags == 0x40U && info.bulk_record.element_count == 8 &&
          info.bulk_record.size_on_disk == 8 &&
          info.bulk_record.placement == UASSET_BULK_PLACEMENT_INLINE);
    /* Bulk record truncated. */
    CHECK(uasset_anim_compressed_header_decode(0U, bytes, header_end + 4U + 8U, 1U, 1U, &info,
                                               &consumed,
                                               NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    /* Inline stream truncated. */
    le32(bytes + header_end, 0U);
    CHECK(uasset_anim_compressed_header_decode(0U, bytes, header_end + 4U + 4U, 1U, 1U, &info,
                                               &consumed,
                                               NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void put_u32(uint8_t* out, uint32_t value, uint8_t swapped) {
    if (swapped != 0U) {
        for (uint32_t i = 0U; i < 4U; ++i) {
            out[i] = (uint8_t)(value >> (24U - 8U * i));
        }
        return;
    }
    le32(out, value);
}

static size_t build_ddc_anim(uint8_t* bytes, uint8_t swapped, size_t* out_header_end) {
    size_t pos = 0U;
    put_u32(bytes + pos, 64U, swapped); /* CompressedRawDataSize */
    pos += 4U;
    put_u32(bytes + pos, 2U, swapped); /* track map count */
    pos += 4U;
    put_u32(bytes + pos, 0x01020304U, swapped); /* TrackIndex 0 */
    pos += 4U;
    put_u32(bytes + pos, 0x11223344U, swapped); /* BoneTreeIndex 0 */
    pos += 4U;
    put_u32(bytes + pos, 0x0A0B0C0DU, swapped); /* TrackIndex 1 */
    pos += 4U;
    put_u32(bytes + pos, 0x55667788U, swapped); /* BoneTreeIndex 1 */
    pos += 4U;
    put_u32(bytes + pos, 2U, swapped); /* curve count */
    pos += 4U;
    put_u32(bytes + pos, 7U, swapped); /* "curve1" 6 chars + NUL */
    pos += 4U;
    memcpy(bytes + pos, "curve1", 6U);
    pos += 6U;
    bytes[pos++] = 0U;
    put_u32(bytes + pos, 3U, swapped); /* "c2" 2 chars + NUL */
    pos += 4U;
    memcpy(bytes + pos, "c2", 2U);
    pos += 2U;
    bytes[pos++] = 0U;
    put_u32(bytes + pos, 8U, swapped); /* NumBytes */
    pos += 4U;
    *out_header_end = pos;
    memcpy(bytes + pos, "12345678", 8U);
    return pos + 8U;
}

static size_t build_indexed_anim(uint8_t* bytes, uint8_t swapped, size_t* out_header_end) {
    size_t pos = 0U;
    put_u32(bytes + pos, 50U, swapped); /* CompressedRawDataSize */
    pos += 4U;
    put_u32(bytes + pos, 1U, swapped); /* track map count */
    pos += 4U;
    put_u32(bytes + pos, 0x10203040U, swapped); /* TrackIndex */
    pos += 4U;
    put_u32(bytes + pos, 0x50607080U, swapped); /* BoneTreeIndex */
    pos += 4U;
    put_u32(bytes + pos, 2U, swapped); /* curve count */
    pos += 4U;
    put_u32(bytes + pos, 4U, swapped); /* FName index 4 */
    pos += 4U;
    put_u32(bytes + pos, 0U, swapped); /* FName number 0 */
    pos += 4U;
    put_u32(bytes + pos, 5U, swapped); /* FName index 5 */
    pos += 4U;
    put_u32(bytes + pos, 7U, swapped); /* FName number 7 */
    pos += 4U;
    put_u32(bytes + pos, 4U, swapped); /* NumBytes */
    pos += 4U;
    *out_header_end = pos;
    memcpy(bytes + pos, "abcd", 4U);
    return pos + 4U;
}

static void test_anim_semantic_decode(void) {
    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        uint8_t ddc_bytes[128] = {0};
        size_t ddc_header_end = 0U;
        const size_t ddc_total = build_ddc_anim(ddc_bytes, swapped, &ddc_header_end);
        uasset_anim_compressed_header_info header;
        memset(&header, 0, sizeof(header));
        uasset_anim_compressed_data* handle = NULL;
        CHECK(uasset_anim_compressed_data_decode(swapped, ddc_bytes, ddc_total, 1U, 0U, &header,
                                                 &handle, NULL) == UASSET_OK);
        CHECK(handle != NULL && header.struct_size == (uint32_t)sizeof(header) &&
              header.compressed_raw_data_size == 64 && header.track_map_count == 2U &&
              header.curve_count == 2U &&
              header.curve_name_storage == (uint32_t)UASSET_CURVE_NAME_STORAGE_DDC_FSTRING &&
              header.num_bytes == 8 && header.track_map_offset == 8U &&
              header.track_map_size == 16U && header.curve_names_offset == 24U &&
              header.curve_names_size == 22U && header.header_end_offset == ddc_header_end &&
              header.byte_stream_offset == ddc_header_end);
        CHECK(uasset_anim_compressed_data_track_count(handle) == 2U &&
              uasset_anim_compressed_data_curve_count(handle) == 2U &&
              uasset_anim_compressed_data_curve_name_storage(handle) ==
                  (uint32_t)UASSET_CURVE_NAME_STORAGE_DDC_FSTRING);
        uasset_anim_track_skeleton_pair pair = {0, 0};
        CHECK(uasset_anim_compressed_data_get_track(handle, 0U, &pair, NULL) == UASSET_OK);
        CHECK(pair.track_index == 0x01020304 && pair.bone_tree_index == 0x11223344);
        CHECK(uasset_anim_compressed_data_get_track(handle, 1U, &pair, NULL) == UASSET_OK);
        CHECK(pair.track_index == 0x0A0B0C0D && pair.bone_tree_index == 0x55667788);
        uasset_string curve = {0};
        CHECK(uasset_anim_compressed_data_get_curve_string(handle, 0U, &curve, NULL) == UASSET_OK);
        CHECK(string_equals(&curve, "curve1"));
        uasset_string_release(&curve);
        CHECK(uasset_anim_compressed_data_get_curve_string(handle, 1U, &curve, NULL) == UASSET_OK);
        const uasset_string owned_curve = curve;
        uasset_name_ref wrong_ref = {123, 456};
        CHECK(uasset_anim_compressed_data_get_curve_name_ref(handle, 0U, &wrong_ref, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(wrong_ref.index == 123 && wrong_ref.number == 456);
        pair.track_index = 99;
        CHECK(uasset_anim_compressed_data_get_track(handle, 2U, &pair, NULL) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              pair.track_index == 99);
        CHECK(uasset_anim_compressed_data_get_curve_string(handle, 2U, &curve, NULL) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              curve.data == owned_curve.data && curve.length == owned_curve.length);
        uasset_anim_compressed_data_release(handle);
        CHECK(string_equals(&owned_curve, "c2"));
        uasset_string_release(&curve);

        uint8_t indexed_bytes[128] = {0};
        size_t indexed_header_end = 0U;
        const size_t indexed_total =
            build_indexed_anim(indexed_bytes, swapped, &indexed_header_end);
        memset(&header, 0, sizeof(header));
        handle = NULL;
        CHECK(uasset_anim_compressed_data_decode(swapped, indexed_bytes, indexed_total, 0U, 0U,
                                                 &header, &handle, NULL) == UASSET_OK);
        CHECK(handle != NULL && header.compressed_raw_data_size == 50 &&
              header.track_map_count == 1U && header.curve_count == 2U &&
              header.curve_name_storage == (uint32_t)UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME &&
              header.num_bytes == 4 && header.track_map_offset == 8U &&
              header.track_map_size == 8U && header.curve_names_offset == 16U &&
              header.curve_names_size == 20U && header.header_end_offset == indexed_header_end &&
              header.byte_stream_offset == indexed_header_end);
        CHECK(uasset_anim_compressed_data_track_count(handle) == 1U &&
              uasset_anim_compressed_data_curve_count(handle) == 2U &&
              uasset_anim_compressed_data_curve_name_storage(handle) ==
                  (uint32_t)UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME);
        CHECK(uasset_anim_compressed_data_get_track(handle, 0U, &pair, NULL) == UASSET_OK);
        CHECK(pair.track_index == 0x10203040 && pair.bone_tree_index == 0x50607080);
        uasset_name_ref name_ref = {0, 0};
        CHECK(uasset_anim_compressed_data_get_curve_name_ref(handle, 0U, &name_ref, NULL) ==
              UASSET_OK);
        CHECK(name_ref.index == 4 && name_ref.number == 0);
        CHECK(uasset_anim_compressed_data_get_curve_name_ref(handle, 1U, &name_ref, NULL) ==
              UASSET_OK);
        CHECK(name_ref.index == 5 && name_ref.number == 7);
        uasset_string wrong_string = {NULL, 0U};
        CHECK(uasset_anim_compressed_data_get_curve_string(handle, 0U, &wrong_string, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(wrong_string.data == NULL && wrong_string.length == 0U);
        name_ref.index = 99;
        CHECK(uasset_anim_compressed_data_get_curve_name_ref(handle, 2U, &name_ref, NULL) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              name_ref.index == 99);
        uasset_anim_compressed_data_release(handle);
    }

    uint8_t truncated_indexed[128] = {0};
    size_t indexed_header_end = 0U;
    (void)build_indexed_anim(truncated_indexed, 0U, &indexed_header_end);
    uasset_anim_compressed_header_info failed_header;
    memset(&failed_header, 0, sizeof(failed_header));
    failed_header.struct_size = 123U;
    failed_header.curve_count = 99U;
    uasset_anim_compressed_data* failed_handle = NULL;
    CHECK(uasset_anim_compressed_data_decode(0U, truncated_indexed, indexed_header_end - 5U, 0U, 0U,
                                             &failed_header, &failed_handle,
                                             NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(failed_handle == NULL && failed_header.struct_size == 123U &&
          failed_header.curve_count == 99U);
    CHECK(uasset_anim_compressed_data_decode(0U, NULL, 4U, 1U, 0U, &failed_header, &failed_handle,
                                             NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_anim_compressed_data_decode(0U, truncated_indexed, sizeof(truncated_indexed), 1U,
                                             0U, NULL, &failed_handle,
                                             NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_anim_compressed_data_decode(0U, truncated_indexed, sizeof(truncated_indexed), 1U,
                                             0U, &failed_header, NULL,
                                             NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_anim_compressed_data_track_count(NULL) == 0U &&
          uasset_anim_compressed_data_curve_count(NULL) == 0U &&
          uasset_anim_compressed_data_curve_name_storage(NULL) == 0U);
    uasset_anim_compressed_data_release(NULL);
    CHECK(uasset_anim_compressed_data_get_track(NULL, 0U, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_anim_compressed_data_get_curve_string(NULL, 0U, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_anim_compressed_data_get_curve_name_ref(NULL, 0U, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_classification();
    test_import_data();
    test_material_and_expression();
    test_texture_and_sound();
    test_anim_header();
    test_anim_semantic_decode();
    return GFailures == 0 ? 0 : 1;
}
