#include <libuasset/libuasset_asset_types.h>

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

static int string_equals(const lu_string* value, const char* expected) {
    const size_t length = strlen(expected);
    return value->data != NULL && value->length == length &&
           memcmp(value->data, expected, length) == 0;
}

static void test_classification(void) {
    lu_asset_class_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_asset_classify_class_path("/Script/Engine.DataTable", &info, NULL) == LU_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(info) &&
          info.family == LU_ASSET_FAMILY_DATA_TABLE && info.has_tagged_properties == 1U &&
          info.has_native_prefix == 1U && info.requires_schema == 1U &&
          info.has_opaque_native_block == 1U);
    CHECK(lu_asset_classify_class_path("/Script/Engine.Texture2D", &info, NULL) == LU_OK);
    CHECK(info.family == LU_ASSET_FAMILY_TEXTURE2D && info.reject_if_cooked == 1U);
    CHECK(lu_asset_classify_class_path("/Script/Engine.MaterialExpression", &info, NULL) ==
          LU_OK);
    CHECK(info.family == LU_ASSET_FAMILY_MATERIAL_EXPRESSION && info.has_native_prefix == 0U);
    CHECK(lu_asset_classify_class_path("/Script/Engine.PrimaryDataAsset", &info, NULL) == LU_OK);
    CHECK(info.family == LU_ASSET_FAMILY_PRIMARY_DATA_ASSET && info.has_native_prefix == 0U);
    CHECK(lu_asset_classify_class_path("/Script/Engine.SoundWave", &info, NULL) == LU_OK);
    CHECK(info.family == LU_ASSET_FAMILY_SOUND_WAVE && info.reject_if_cooked == 1U);
    CHECK(lu_asset_classify_class_path("/Script/UMG.UserWidget", &info, NULL) == LU_OK);
    CHECK(info.family == LU_ASSET_FAMILY_USER_WIDGET);
    CHECK(lu_asset_classify_class_path("/Script/EnhancedInput.InputAction", &info, NULL) ==
          LU_OK);
    CHECK(info.family == LU_ASSET_FAMILY_INPUT_ACTION);
    CHECK(lu_asset_classify_class_path("/Script/Niagara.NiagaraSystem", &info, NULL) == LU_OK);
    CHECK(info.family == LU_ASSET_FAMILY_NIAGARA && info.has_opaque_native_block == 1U);
    CHECK(lu_asset_classify_class_path("/Script/Game.CustomThing", &info, NULL) == LU_OK);
    CHECK(info.family == LU_ASSET_FAMILY_UNKNOWN && info.has_tagged_properties == 0U);
    CHECK(lu_asset_classify_class_path(NULL, &info, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_asset_classify_class_path("/Script/Engine.World", NULL, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
}

static void test_import_data(void) {
    const char* json = "{\"a\":1}";
    uint8_t bytes[32] = {0};
    le32(bytes, (uint32_t)(strlen(json) + 1U));
    memcpy(bytes + 4U, json, strlen(json));
    bytes[4U + strlen(json)] = 0U;
    lu_string out = {0};
    size_t consumed = 99U;
    CHECK(lu_asset_import_data_decode(0U, bytes, sizeof(bytes), 1U, &out, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 4U + strlen(json) + 1U && string_equals(&out, json));
    lu_string_release(&out);

    consumed = 99U;
    CHECK(lu_asset_import_data_decode(0U, bytes, sizeof(bytes), 0U, &out, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 0U && string_equals(&out, ""));
    lu_string_release(&out);
    CHECK(lu_asset_import_data_decode(0U, bytes, 3U, 1U, &out, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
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
    lu_byte_range ranges[2] = {{0, 0}, {0, 0}};
    uint32_t count = 0U;
    uint64_t consumed = 99U;
    CHECK(lu_material_shader_maps_decode(0U, maps, pos, ranges, 2U, &count, &consumed, NULL) ==
          LU_OK);
    CHECK(count == 2U && consumed == pos);
    CHECK(ranges[0].offset == 8U && ranges[0].size == 3U && ranges[1].offset == 15U &&
          ranges[1].size == 2U);
    CHECK(lu_material_shader_maps_decode(0U, maps, pos, NULL, 0U, &count, &consumed, NULL) ==
          LU_OK);
    CHECK(count == 2U && consumed == pos);
    /* Truncated block length is malformed. */
    uint8_t bad[8] = {0};
    le32(bad, 1U);
    le32(bad + 4U, 5U);
    CHECK(lu_material_shader_maps_decode(0U, bad, sizeof(bad), NULL, 0U, &count, &consumed,
                                         NULL) == LU_ERROR_MALFORMED_STRUCTURE);
    uint8_t negative[4] = {0};
    le32(negative, 0xFFFFFFFFU);
    CHECK(lu_material_shader_maps_decode(0U, negative, sizeof(negative), NULL, 0U, &count,
                                         &consumed, NULL) == LU_ERROR_MALFORMED_STRUCTURE);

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
    lu_expression_input_info info;
    memset(&info, 0, sizeof(info));
    size_t input_consumed = 0U;
    CHECK(lu_expression_input_decode(0U, input, sizeof(input), 1U, &info, &input_consumed,
                                     NULL) == LU_OK);
    CHECK(input_consumed == 36U && info.expression_ref == 5 && info.output_index == 2 &&
          info.has_input_name == 1U && info.input_name_index == 7 &&
          info.input_name_number == 0 && info.mask == 1 && info.mask_a == 5 &&
          info.opaque_tail_offset == 36U);
    memset(&info, 0, sizeof(info));
    CHECK(lu_expression_input_decode(0U, input, sizeof(input), 0U, &info, &input_consumed,
                                     NULL) == LU_OK);
    CHECK(input_consumed == 28U && info.has_input_name == 0U &&
          info.opaque_tail_offset == 28U);
    CHECK(lu_expression_input_decode(0U, input, 7U, 0U, &info, &input_consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
}

static void test_texture_and_sound(void) {
    uint8_t cooked[6] = {0x01U, 0x82U, 1U, 0U, 0U, 0U};
    lu_texture2d_prefix_info texture;
    memset(&texture, 0, sizeof(texture));
    size_t consumed = 0U;
    CHECK(lu_texture2d_prefix_decode(0U, cooked, sizeof(cooked), &texture, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 6U && texture.global_strip_flags == 0x01U &&
          texture.class_strip_flags == 0x82U && texture.b_cooked == 1U &&
          texture.has_cooked_platform_block == 1U && texture.platform_block_offset == 6U);
    CHECK(lu_texture2d_validate_uncooked(&texture, NULL) == LU_ERROR_UNSUPPORTED_COOKED);
    uint8_t uncooked[6] = {0U, 0U, 0U, 0U, 0U, 0U};
    CHECK(lu_texture2d_prefix_decode(0U, uncooked, sizeof(uncooked), &texture, &consumed, NULL) ==
          LU_OK);
    CHECK(texture.b_cooked == 0U && lu_texture2d_validate_uncooked(&texture, NULL) == LU_OK);
    CHECK(lu_texture2d_prefix_decode(0U, uncooked, 5U, &texture, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(lu_texture2d_validate_uncooked(NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);

    uint8_t sound[16] = {0};
    size_t sound_pos = 0U;
    le32(sound + sound_pos, 0x1U | 0x2U | (5U << 2U));
    sound_pos += 4U;
    le32(sound + sound_pos, 3U);
    sound_pos += 4U;
    le32(sound + sound_pos, 1U);
    sound_pos += 4U;
    lu_sound_wave_prefix_info wave;
    memset(&wave, 0, sizeof(wave));
    CHECK(lu_sound_wave_prefix_decode(0U, sound, sound_pos, 1U, &wave, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 12U && wave.flags == 0x17U && wave.is_cooked == 1U &&
          wave.has_owner_loading_behavior == 1U && wave.loading_behavior == 5U &&
          wave.has_legacy_compression_name == 1U && wave.legacy_compression_index == 3 &&
          wave.legacy_compression_number == 1 && wave.opaque_tail_offset == 12U);
    memset(&wave, 0, sizeof(wave));
    CHECK(lu_sound_wave_prefix_decode(0U, sound, 4U, 0U, &wave, &consumed, NULL) == LU_OK);
    CHECK(consumed == 4U && wave.has_legacy_compression_name == 0U &&
          wave.opaque_tail_offset == 4U);
    CHECK(lu_sound_wave_prefix_decode(0U, sound, 3U, 0U, &wave, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);

    uint8_t cue[8] = {0x01U, 0x02U, 0U, 0U, 0U, 0U, 0U, 0U};
    lu_sound_cue_prefix_info cue_info;
    memset(&cue_info, 0, sizeof(cue_info));
    CHECK(lu_sound_cue_prefix_decode(0U, cue, sizeof(cue), 1U, &cue_info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 6U && cue_info.has_strip_and_graph == 1U &&
          cue_info.global_strip_flags == 0x01U && cue_info.class_strip_flags == 0x02U &&
          cue_info.sound_cue_graph_ref == 0 && cue_info.opaque_tail_offset == 6U);
    memset(&cue_info, 0, sizeof(cue_info));
    CHECK(lu_sound_cue_prefix_decode(0U, cue, sizeof(cue), 0U, &cue_info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 0U && cue_info.has_strip_and_graph == 0U);
    CHECK(lu_sound_cue_prefix_decode(0U, cue, 5U, 1U, &cue_info, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);

    uint8_t material[4] = {1U, 0U, 0U, 0U};
    lu_material_interface_prefix_info material_info;
    memset(&material_info, 0, sizeof(material_info));
    CHECK(lu_material_interface_prefix_decode(0U, material, sizeof(material), 1U, &material_info,
                                              &consumed, NULL) == LU_OK);
    CHECK(consumed == 4U && material_info.has_saved_cached_expression_data == 1U &&
          material_info.opaque_tail_offset == 4U);
    memset(&material_info, 0, sizeof(material_info));
    CHECK(lu_material_interface_prefix_decode(0U, material, sizeof(material), 0U, &material_info,
                                              &consumed, NULL) == LU_OK);
    CHECK(consumed == 0U && material_info.opaque_tail_offset == 0U);
    CHECK(lu_material_interface_prefix_decode(0U, material, 3U, 1U, &material_info, &consumed,
                                              NULL) == LU_ERROR_MALFORMED_STRUCTURE);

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
    lu_static_mesh_prefix_info mesh_info;
    memset(&mesh_info, 0, sizeof(mesh_info));
    CHECK(lu_static_mesh_prefix_decode(0U, mesh, mesh_pos, 1U, &mesh_info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == 30U && mesh_info.b_cooked == 1U &&
          mesh_info.has_nav_collision_ref == 1U && mesh_info.body_setup_ref == -1 &&
          mesh_info.nav_collision_ref == -1 && mesh_info.lighting_guid_words[0] == 0x11U &&
          mesh_info.lighting_guid_words[3] == 0x44U && mesh_info.opaque_tail_offset == 30U);
    memset(&mesh_info, 0, sizeof(mesh_info));
    CHECK(lu_static_mesh_prefix_decode(0U, mesh, 26U, 0U, &mesh_info, &consumed, NULL) == LU_OK);
    CHECK(consumed == 26U && mesh_info.has_nav_collision_ref == 0U);
    CHECK(lu_static_mesh_prefix_decode(0U, mesh, 10U, 0U, &mesh_info, &consumed, NULL) ==
          LU_ERROR_MALFORMED_STRUCTURE);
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
    lu_anim_compressed_header_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(lu_anim_compressed_header_decode(0U, bytes, pos, 1U, 0U, &info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == header_end && info.compressed_raw_data_size == 100 &&
          info.track_map_count == 1U && info.curve_count == 2U && info.num_bytes == 8 &&
          info.header_end_offset == header_end && info.byte_stream_offset == header_end &&
          info.has_bulk_data_flag == 0U && info.uses_bulk_data_for_load == 0U);
    CHECK(lu_anim_compressed_header_decode(0U, bytes, pos, 0U, 0U, &info, &consumed, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    /* Bulk-data flag path with true flag. */
    le32(bytes + header_end, 1U);
    memset(&info, 0, sizeof(info));
    CHECK(lu_anim_compressed_header_decode(0U, bytes, pos, 1U, 1U, &info, &consumed, NULL) ==
          LU_OK);
    CHECK(consumed == header_end + 4U && info.has_bulk_data_flag == 1U &&
          info.uses_bulk_data_for_load == 1U && info.byte_stream_offset == 0U);
    /* Inline stream truncated. */
    le32(bytes + header_end, 0U);
    CHECK(lu_anim_compressed_header_decode(0U, bytes, header_end + 4U + 4U, 1U, 1U, &info,
                                           &consumed, NULL) == LU_ERROR_MALFORMED_STRUCTURE);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_classification();
    test_import_data();
    test_material_and_expression();
    test_texture_and_sound();
    test_anim_header();
    return GFailures == 0 ? 0 : 1;
}
