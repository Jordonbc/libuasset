// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/audio_assets.h>
#include <libuasset/advanced/assets/audio_umg_conformance.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

static void test_flags(void) {
    uasset_audio_flags_info info;
    memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    CHECK(uasset_conformance_classify_audio_flags(0x85U, &info, NULL) == UASSET_OK);
    CHECK(info.flags == 0x85U && info.is_cooked && !info.has_owner_loading_behavior);
    CHECK(info.loading_behavior == 1U && info.unknown_flags == 0x80U &&
          info.has_unknown_flags == 1U);
    CHECK(uasset_conformance_classify_audio_flags(0U, NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_cue_points(void) {
    uasset_audio_cue_point_desc desc[2];
    memset(desc, 0, sizeof(desc));
    desc[0].struct_size = sizeof(desc[0]);
    desc[0].cue_point_id = 5;
    desc[0].frame_position = 10;
    desc[0].frame_length = 20;
    desc[0].is_loop_region = 1U;
    desc[0].label = "Loop";
    desc[0].label_size = strlen("Loop");
    desc[1].struct_size = sizeof(desc[1]);
    desc[1].cue_point_id = -2;
    desc[1].frame_position = 30;
    desc[1].frame_length = 0;
    uint8_t* data = NULL;
    size_t size = 0;
    CHECK(uasset_conformance_encode_cue_points(0U, desc, 2U, &data, &size, NULL) == UASSET_OK);
    CHECK(data != NULL && size > 0U);
    uasset_audio_cue_points* points = NULL;
    CHECK(uasset_conformance_decode_cue_points(0U, data, size, &points, NULL) == UASSET_OK);
    CHECK(points != NULL);
    uasset_buffer_release(data);
    uint32_t count = 0;
    CHECK(uasset_conformance_cue_points_count(points, &count, NULL) == UASSET_OK);
    CHECK(count == 2U);
    uasset_audio_cue_point_info info;
    memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    uasset_string label = {NULL, 0};
    CHECK(uasset_conformance_cue_points_get(points, 0U, &info, &label, NULL) == UASSET_OK);
    CHECK(info.cue_point_id == 5 && info.frame_position == 10 && info.frame_length == 20);
    CHECK(info.is_loop_region == 1U && label.data != NULL && label.length == 4U &&
          memcmp(label.data, "Loop", 4U) == 0);
    uasset_string_release(&label);
    CHECK(uasset_conformance_cue_points_get(points, 5U, &info, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_conformance_cue_points_release(points);
    CHECK(uasset_conformance_decode_cue_points(0U, (const uint8_t*)"\x01", 1U, &points, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_seek_table(void) {
    uasset_chunk_seek_table* empty = NULL;
    CHECK(uasset_conformance_decode_chunk_seek_table(0U, NULL, 0U, &empty, NULL) == UASSET_OK);
    uasset_chunk_seek_table_info empty_info;
    memset(&empty_info, 0, sizeof(empty_info));
    empty_info.struct_size = sizeof(empty_info);
    CHECK(uasset_conformance_chunk_seek_table_get_info(empty, &empty_info, NULL) == UASSET_OK);
    CHECK(empty_info.empty == 1U && empty_info.encoded_size == 0U);
    uasset_conformance_chunk_seek_table_release(empty);

    const uint16_t values[3] = {0U, 100U, 1000U};
    uasset_chunk_seek_table_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.mode = UASSET_CHUNK_SEEK_CONSTANT;
    desc.audio_frames_per_entry = 64U;
    desc.start_time_offset = 10U;
    desc.constant_values = values;
    desc.constant_value_count = 3U;
    uint8_t* data = NULL;
    size_t size = 0;
    CHECK(uasset_conformance_encode_chunk_seek_table(0U, &desc, &data, &size, NULL) == UASSET_OK);
    CHECK(data != NULL && size > 0U);
    uasset_chunk_seek_table* table = NULL;
    CHECK(uasset_conformance_decode_chunk_seek_table(0U, data, size, &table, NULL) == UASSET_OK);
    uasset_buffer_release(data);
    CHECK(table != NULL);
    uasset_chunk_seek_table_info info;
    memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    CHECK(uasset_conformance_chunk_seek_table_get_info(table, &info, NULL) == UASSET_OK);
    CHECK(info.mode == UASSET_CHUNK_SEEK_CONSTANT && info.audio_frames_per_entry == 64U &&
          info.start_time_offset == 10U && info.constant_value_count == 3U && info.empty == 0U &&
          info.encoded_size == size);
    uint16_t value = 0U;
    CHECK(uasset_conformance_chunk_seek_table_get_constant(table, 2U, &value, NULL) == UASSET_OK);
    CHECK(value == 1000U);
    CHECK(uasset_conformance_chunk_seek_table_get_constant(table, 3U, &value, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_conformance_chunk_seek_table_release(table);

    const uint16_t offsets[2] = {0U, 10U};
    const uint16_t times[2] = {50U, 60U};
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.mode = UASSET_CHUNK_SEEK_VARIABLE;
    desc.first_time_item = 50U;
    desc.offset_values = offsets;
    desc.offset_value_count = 2U;
    desc.time_values = times;
    desc.time_value_count = 2U;
    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        CHECK(uasset_conformance_encode_chunk_seek_table(swapped, &desc, &data, &size, NULL) ==
              UASSET_OK);
        CHECK(uasset_conformance_decode_chunk_seek_table(swapped, data, size, &table, NULL) ==
              UASSET_OK);
        uasset_buffer_release(data);
        memset(&info, 0, sizeof(info));
        info.struct_size = sizeof(info);
        CHECK(uasset_conformance_chunk_seek_table_get_info(table, &info, NULL) == UASSET_OK);
        CHECK(info.mode == UASSET_CHUNK_SEEK_VARIABLE && info.first_time_item == 50U &&
              info.offset_value_count == 2U && info.time_value_count == 2U);
        CHECK(uasset_conformance_chunk_seek_table_get_time(table, 1U, &value, NULL) == UASSET_OK &&
              value == 60U);
        uasset_conformance_chunk_seek_table_release(table);
    }
    const uint8_t bad_variable[] = {'S', 'E', 'E', 'K', 1U, 0U, 0U, 0U, 0U, 0U,
                                    0U,  0U,  0U,  1U,  0U, 0U, 0U, 0U, 0U};
    CHECK(uasset_conformance_decode_chunk_seek_table(0U, bad_variable, sizeof(bad_variable), &table,
                                                     NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_streamed_chunk(void) {
    uasset_bulk_record_info bulk;
    memset(&bulk, 0, sizeof(bulk));
    bulk.struct_size = sizeof(bulk);
    bulk.element_count = 1;
    bulk.size_on_disk = 0;
    bulk.offset = 0;
    uasset_streamed_audio_chunk_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.packed_flags = 0x1U;
    desc.bulk = &bulk;
    desc.data_size = 4;
    desc.audio_data_size = 4;
    uint8_t* data = NULL;
    size_t size = 0;
    CHECK(uasset_conformance_encode_streamed_audio_chunk(0U, &desc, &data, &size, NULL) ==
          UASSET_OK);
    CHECK(data != NULL && size > 0U);
    uasset_streamed_audio_chunk_info decoded;
    memset(&decoded, 0, sizeof(decoded));
    decoded.struct_size = sizeof(decoded);
    CHECK(uasset_conformance_decode_streamed_audio_chunk(0U, data, size, &decoded, NULL, NULL) ==
          UASSET_OK);
    CHECK(decoded.cooked == 1U && decoded.data_size == 4 && decoded.audio_data_size == 4 &&
          decoded.encoded_size == size && !decoded.has_derived_data_key);
    uasset_buffer_release(data);
}

static void test_gates_and_nne(void) {
    uasset_conformance_version_inputs inputs;
    memset(&inputs, 0, sizeof(inputs));
    inputs.struct_size = sizeof(inputs);
    inputs.ue4_version = 522;
    inputs.ue5_version = 1018;
    inputs.framework_version = 11;
    inputs.fortnite_main_version = 69;
    inputs.fortnite_season_version = 13;
    inputs.fortnite_release_version = 3;
    inputs.ue5_main_stream_version = 65;
    inputs.ue5_special_project_version = 4;
    inputs.ue5_release_version = 19;
    inputs.editor_version = 15;
    inputs.rendering_version = 77;
    uasset_conformance_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    CHECK(uasset_conformance_derive_gates(&inputs, &gates, NULL) == UASSET_OK);
    CHECK(gates.sound_wave_legacy_compression_name == 1U);
    CHECK(gates.sound_wave_editor_bulk_data == 0U);
    CHECK(gates.widget_bgc_legacy_named_slots == 1U);
    CHECK(gates.input_mapping_context_legacy_mappings == 1U);
    CHECK(gates.string_table_read_dev_notes == 0U);
    CHECK(gates.actor_serialize_label_in_cooked_builds == 1U);
    CHECK(gates.actor_grid_placement_fixup == 1U);
    CHECK(gates.actor_component_ucs_sparse_storage == 0U);
    CHECK(gates.editor_static_mesh_section_info_modern == 1U);
    CHECK(gates.rendering_sky_atmosphere_static_lighting_versioning == 1U);

    uasset_nne_model_data* model = NULL;
    const uint8_t short_bytes[2] = {1U, 2U};
    CHECK(uasset_conformance_decode_nne_model_data(0U, short_bytes, sizeof(short_bytes), 6, 0U, 0U,
                                                   &model,
                                                   NULL) == UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(model == NULL);
}

static void test_extended_api(void) {
    uasset_curve_table_prefix_info prefix;
    memset(&prefix, 0, sizeof(prefix));
    prefix.struct_size = sizeof(prefix);
    prefix.num_rows = 2;
    prefix.mode = 1U;
    uint8_t* data = NULL;
    size_t size = 0;
    CHECK(uasset_conformance_encode_curve_table_prefix(0U, &prefix, 1U, &data, &size, NULL) ==
          UASSET_OK);
    CHECK(data != NULL && size == 5U);
    uasset_curve_table_prefix_info decoded;
    memset(&decoded, 0, sizeof(decoded));
    decoded.struct_size = sizeof(decoded);
    CHECK(uasset_conformance_decode_curve_table_prefix(0U, data, size, 1U, &decoded, NULL) ==
          UASSET_OK);
    CHECK(decoded.num_rows == 2 && decoded.mode == 1U && decoded.mode_byte_present == 1U &&
          decoded.rows_offset == 5U && decoded.rows_size == 0U);
    uasset_buffer_release(data);
    prefix.mode = 3U;
    CHECK(uasset_conformance_encode_curve_table_prefix(0U, &prefix, 1U, &data, &size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    CHECK(uasset_conformance_validate_enhanced_input_save_version(3, 3, NULL) == UASSET_OK);
    CHECK(uasset_conformance_validate_enhanced_input_save_version(4, 3, NULL) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(uasset_conformance_validate_enhanced_input_save_version(-1, 3, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    const char* json = "[{\"bImportScene\":\"true\",\"BluePrintFullName\":\"BP_A\"}]";
    CHECK(uasset_conformance_validate_fbx_scene_json(json, strlen(json), NULL) == UASSET_OK);
    CHECK(uasset_conformance_validate_fbx_scene_json("{}", 2U, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_string normalized = {NULL, 0};
    CHECK(uasset_conformance_normalize_fbx_scene_json(json, strlen(json), &normalized, NULL) ==
          UASSET_OK);
    CHECK(normalized.data != NULL && normalized.length > 0U);
    uasset_string_release(&normalized);
    CHECK(uasset_conformance_normalize_fbx_scene_json("{}", 2U, &normalized, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_sound_wave_sequence_decode(void) {
    const uint8_t cooked[] = {0x01U, 0x00U, 0x00U, 0x00U, /* Flags: cooked. */
                              0x00U, 0x00U, 0x00U, 0x00U, /* Cue count 0. */
                              0x00U, 0x00U, 0x00U, 0x00U, /* Format count 0. */
                              0x04U, 0x03U, 0x02U, 0x01U, 0x08U, 0x07U, 0x06U, 0x05U,
                              0x0CU, 0x0BU, 0x0AU, 0x09U, 0x10U, 0x0FU, 0x0EU, 0x0DU};
    uasset_sound_wave_sequence_options options;
    memset(&options, 0, sizeof(options));
    options.struct_size = sizeof(options);
    options.serialize_cue_points = 1U;
    options.streaming_disabled = 1U;
    uasset_sound_wave_sequence_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_sound_wave_sequence_decode(0U, cooked, sizeof(cooked), &options, &info, NULL) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.native.is_cooked == 1U &&
          info.has_cue_points == 1U && info.cue_point_count == 0U &&
          info.has_cooked_format_container == 1U && info.format_count == 0U &&
          info.native.compressed_data_guid_offset == 12U && info.consumed == sizeof(cooked));
    CHECK(info.native.compressed_data_guid_words[0] == 0x01020304U &&
          info.native.compressed_data_guid_words[3] == 0x0D0E0F10U);
    uint8_t trailing[sizeof(cooked) + 1U];
    memcpy(trailing, cooked, sizeof(cooked));
    trailing[sizeof(cooked)] = 0xAAU;
    CHECK(uasset_sound_wave_sequence_decode(0U, trailing, sizeof(trailing), &options, &info,
                                            NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    options.reserved[0] = 1U;
    CHECK(uasset_sound_wave_sequence_decode(0U, cooked, sizeof(cooked), &options, &info, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

int main(void) {
    test_flags();
    test_sound_wave_sequence_decode();
    test_cue_points();
    test_seek_table();
    test_streamed_chunk();
    test_gates_and_nne();
    test_extended_api();
    if (g_failures == 0) {
        printf("[PASS] integration.c.assets.audio_umg_conformance\n");
        return 0;
    }
    return 1;
}
