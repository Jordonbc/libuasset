// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_umg_input_conformance.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace libuasset;

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    put_u32(out, static_cast<std::uint32_t>(value));
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_fstring(std::vector<std::uint8_t>& out, const std::string& text) {
    if (text.empty()) {
        put_i32(out, 0);
        return;
    }
    put_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

void put_bytes(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& bytes) {
    put_i32(out, static_cast<std::int32_t>(bytes.size()));
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void put_bytes64(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& bytes) {
    put_u64(out, static_cast<std::uint64_t>(bytes.size()));
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void put_string_list(std::vector<std::uint8_t>& out, const std::vector<std::string>& values) {
    put_i32(out, static_cast<std::int32_t>(values.size()));
    for (const std::string& value : values) {
        put_fstring(out, value);
    }
}

void put_guid(std::vector<std::uint8_t>& out, std::uint32_t a, std::uint32_t b, std::uint32_t c,
              std::uint32_t d) {
    put_u32(out, a);
    put_u32(out, b);
    put_u32(out, c);
    put_u32(out, d);
}

void put_byte_map(std::vector<std::uint8_t>& out,
                  const std::vector<std::pair<std::string, std::vector<std::uint8_t>>>& map,
                  bool size64) {
    put_i32(out, static_cast<std::int32_t>(map.size()));
    for (const std::pair<std::string, std::vector<std::uint8_t>>& entry : map) {
        put_fstring(out, entry.first);
        if (size64)
            put_bytes64(out, entry.second);
        else
            put_bytes(out, entry.second);
    }
}

void put_model_items_v0(std::vector<std::uint8_t>& out) {
    put_i32(out, 1);
    put_fstring(out, "RuntimeA");
    put_bytes(out, {1U, 2U});
}

void put_model_items_v2(std::vector<std::uint8_t>& out) {
    put_i32(out, 1);
    put_fstring(out, "RuntimeA");
    put_u32(out, 16U);
    put_u64(out, 3U);
    out.insert(out.end(), {4U, 5U, 6U});
}

void test_nne_versions() {
    const std::vector<std::uint8_t> file_data{9U, 8U, 7U};
    /* V0 */
    std::vector<std::uint8_t> v0;
    put_fstring(v0, "ONNX");
    put_bytes(v0, file_data);
    put_guid(v0, 1, 2, 3, 4);
    put_model_items_v0(v0);
    {
        const ValueResult<NneModelData> decoded = decode_nne_model_data(false, v0, 0, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->version == 0 && decoded->file_type == "ONNX");
            CHECK(decoded->file_data == file_data);
            CHECK(decoded->file_id == (Guid{1, 2, 3, 4}));
            CHECK(decoded->model_data.size() == 1U &&
                  decoded->model_data[0].runtime_name == "RuntimeA" &&
                  decoded->model_data[0].memory_alignment == 0U &&
                  decoded->model_data[0].data == std::vector<std::uint8_t>({1U, 2U}));
            CHECK(decoded->consumed == v0.size());
        }
    }
    /* V1 with and without cooked package omission. */
    std::vector<std::uint8_t> v1;
    put_string_list(v1, {"Win64", "Linux"});
    put_i32(v1, 77);
    put_fstring(v1, "NNEF");
    put_bytes(v1, file_data);
    put_guid(v1, 5, 6, 7, 8);
    put_model_items_v0(v1);
    {
        const ValueResult<NneModelData> decoded = decode_nne_model_data(false, v1, 1, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->target_runtimes.size() == 2U && decoded->target_runtimes[0] == "Win64");
            CHECK(decoded->has_import_data_ref && decoded->import_data_ref == 77);
            CHECK(decoded->model_data.size() == 1U);
        }
    }
    std::vector<std::uint8_t> v1_cooked;
    put_fstring(v1_cooked, "NNEF");
    put_bytes(v1_cooked, file_data);
    put_guid(v1_cooked, 5, 6, 7, 8);
    put_model_items_v0(v1_cooked);
    {
        const ValueResult<NneModelData> decoded =
            decode_nne_model_data(false, v1_cooked, 1, true, true);
        CHECK(decoded.has_value() && decoded->target_runtimes.empty() &&
              !decoded->has_import_data_ref);
    }
    /* V2 */
    std::vector<std::uint8_t> v2;
    put_string_list(v2, {"Win64"});
    put_fstring(v2, "ONNX");
    put_bytes(v2, file_data);
    put_guid(v2, 9, 10, 11, 12);
    put_model_items_v2(v2);
    {
        const ValueResult<NneModelData> decoded = decode_nne_model_data(false, v2, 2, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->model_data.size() == 1U &&
                  decoded->model_data[0].memory_alignment == 16U &&
                  decoded->model_data[0].data == std::vector<std::uint8_t>({4U, 5U, 6U}));
        }
    }
    /* V3 */
    std::vector<std::uint8_t> v3;
    put_string_list(v3, {"Win64"});
    put_fstring(v3, "ONNX");
    put_bytes(v3, file_data);
    put_byte_map(v3, {{"weights", {10U, 11U}}}, false);
    put_guid(v3, 13, 14, 15, 16);
    put_model_items_v2(v3);
    {
        const ValueResult<NneModelData> decoded = decode_nne_model_data(false, v3, 3, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->additional_file_data.size() == 1U &&
                  decoded->additional_file_data[0].first == "weights" &&
                  decoded->additional_file_data[0].second == std::vector<std::uint8_t>({10U, 11U}));
            CHECK(decoded->runtime_settings.empty());
        }
    }
    /* V4 uses 64-bit arrays. */
    std::vector<std::uint8_t> v4;
    put_string_list(v4, {"Win64"});
    put_fstring(v4, "ONNX");
    put_bytes64(v4, file_data);
    put_byte_map(v4, {{"weights", {10U, 11U}}}, true);
    put_guid(v4, 17, 18, 19, 20);
    put_model_items_v2(v4);
    {
        const ValueResult<NneModelData> decoded = decode_nne_model_data(false, v4, 4, false, false);
        CHECK(decoded.has_value() && decoded->file_data == file_data &&
              decoded->additional_file_data.size() == 1U);
    }
    /* V5 adds runtime settings before FileId. */
    std::vector<std::uint8_t> v5;
    put_string_list(v5, {"Win64", "Linux"});
    put_fstring(v5, "ONNX");
    put_bytes64(v5, file_data);
    put_byte_map(v5, {{"weights", {10U, 11U}}}, true);
    put_byte_map(v5, {{"threads", {4U}}}, true);
    put_guid(v5, 21, 22, 23, 24);
    put_model_items_v2(v5);
    {
        const ValueResult<NneModelData> decoded = decode_nne_model_data(false, v5, 5, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->target_runtimes.size() == 2U);
            CHECK(decoded->runtime_settings.size() == 1U &&
                  decoded->runtime_settings[0].first == "threads");
            CHECK(decoded->model_data.size() == 1U && decoded->consumed == v5.size());
        }
        /* Non-cooked canonical save strips model-data items and writes V5. */
        const ValueResult<std::vector<std::uint8_t>> saved =
            encode_nne_model_data(false, *decoded, false);
        CHECK(saved.has_value());
        if (saved) {
            const ValueResult<NneModelData> reload =
                decode_nne_model_data(false, *saved, 5, false, false);
            CHECK(reload.has_value() && reload->target_runtimes.size() == 2U &&
                  reload->runtime_settings.size() == 1U && reload->model_data.empty());
        }
        /* Cooked save writes placeholder source fields and retains model data. */
        const ValueResult<std::vector<std::uint8_t>> cooked =
            encode_nne_model_data(false, *decoded, true);
        CHECK(cooked.has_value());
        if (cooked) {
            const ValueResult<NneModelData> reload =
                decode_nne_model_data(false, *cooked, 5, true, true);
            CHECK(reload.has_value() && reload->target_runtimes.empty() &&
                  reload->file_type.empty() && reload->file_data.empty() &&
                  reload->additional_file_data.empty() && reload->runtime_settings.empty() &&
                  reload->file_id.is_zero());
            CHECK(reload->model_data.size() == 1U &&
                  reload->model_data[0].runtime_name == "RuntimeA" &&
                  reload->model_data[0].memory_alignment == 16U &&
                  reload->model_data[0].data == std::vector<std::uint8_t>({4U, 5U, 6U}));
        }
    }
    /* Swapped V5 roundtrip through canonical writer. */
    {
        const ValueResult<NneModelData> decoded = decode_nne_model_data(false, v5, 5, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            const ValueResult<std::vector<std::uint8_t>> swapped_bytes =
                encode_nne_model_data(true, *decoded, false);
            CHECK(swapped_bytes.has_value());
            if (swapped_bytes) {
                const ValueResult<NneModelData> reload =
                    decode_nne_model_data(true, *swapped_bytes, 5, false, false);
                CHECK(reload.has_value() && reload->target_runtimes.size() == 2U &&
                      reload->runtime_settings.size() == 1U);
            }
        }
    }
    const std::vector<std::uint8_t> before{1U, 2U, 3U};
    const ValueResult<NneModelData> unknown = decode_nne_model_data(false, before, 6, false, false);
    CHECK(!unknown && unknown.error().category == ErrorCategory::unsupported_version);
    CHECK(!decode_nne_model_data(false, before, -1, false, false));
    CHECK(!decode_nne_model_data(false, std::vector<std::uint8_t>{1U, 2U}, 5, false, false));
}

void test_serialize_as_string_and_string_table() {
    SerializedAsString ansi;
    ansi.text = "abc";
    const ValueResult<std::vector<std::uint8_t>> a_bytes = encode_serialized_as_string(false, ansi);
    CHECK(a_bytes.has_value() &&
          *a_bytes == std::vector<std::uint8_t>({4U, 0U, 0U, 0U, 'a', 'b', 'c', 0U}));
    if (a_bytes) {
        const ValueResult<SerializedAsString> decoded =
            decode_serialized_as_string(false, *a_bytes);
        CHECK(decoded.has_value() && !decoded->utf16 && decoded->text == "abc");
    }
    SerializedAsString wide;
    wide.text = "A";
    wide.utf16 = true;
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> w_bytes =
            encode_serialized_as_string(swapped, wide);
        CHECK(w_bytes.has_value());
        if (!w_bytes)
            continue;
        CHECK(w_bytes->size() == 8U);
        const ValueResult<SerializedAsString> decoded =
            decode_serialized_as_string(swapped, *w_bytes);
        CHECK(decoded.has_value() && decoded->utf16 && decoded->text == "A");
    }
    const std::vector<std::uint8_t> zero_length{0U, 0U, 0U, 0U};
    const ValueResult<SerializedAsString> zero = decode_serialized_as_string(false, zero_length);
    CHECK(zero.has_value() && zero->text.empty());
    const std::vector<std::uint8_t> missing_nul{2U, 0U, 0U, 0U, 'a', 'b'};
    CHECK(!decode_serialized_as_string(false, missing_nul));

    StringTableData table;
    table.table_namespace.text = "Game";
    table.has_editor_data = true;
    table.editor_data_version = 3;
    StringTableEntry entry;
    entry.key.text = "Key1";
    entry.source_string = FString::from_ascii("Hello");
    entry.has_dev_notes = true;
    entry.dev_notes = FString::from_ascii("Notes");
    entry.metadata.emplace_back(NameRef{5, 1}, FString::from_ascii("Value"));
    table.entries.push_back(entry);
    StringTableEntry wide_entry;
    wide_entry.key.text = "Key2";
    wide_entry.key.utf16 = true;
    wide_entry.source_string = FString::empty();
    wide_entry.has_dev_notes = true;
    wide_entry.dev_notes = FString::empty();
    table.entries.push_back(wide_entry);
    table.metadata_map.emplace_back("Key1", std::vector<std::pair<NameRef, FString>>{
                                                {NameRef{6, 0}, FString::from_ascii("Meta")}});
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_string_table(swapped, table, true);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<StringTableData> decoded =
            decode_string_table(swapped, *bytes, true, true);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->table_namespace.text == "Game");
        CHECK(decoded->editor_data_version == 3);
        CHECK(decoded->entries.size() == 2U);
        CHECK(decoded->entries[0].key.text == "Key1" &&
              decoded->entries[0].source_string.to_utf8() == "Hello");
        CHECK(decoded->entries[0].has_dev_notes &&
              decoded->entries[0].dev_notes.to_utf8() == "Notes");
        CHECK(decoded->entries[1].key.utf16 && decoded->entries[1].key.text == "Key2");
        CHECK(decoded->metadata_map.size() == 1U && decoded->metadata_map[0].first == "Key1" &&
              decoded->metadata_map[0].second[0].second.to_utf8() == "Meta");
        CHECK(decoded->consumed == bytes->size());
        const ValueResult<std::vector<std::uint8_t>> again =
            encode_string_table(swapped, *decoded, true);
        CHECK(again.has_value() && *again == *bytes);
    }
    const ValueResult<std::vector<std::uint8_t>> bytes = encode_string_table(false, table, true);
    CHECK(bytes.has_value());
    if (bytes) {
        const ValueResult<std::vector<std::uint8_t>> without_notes =
            encode_string_table(false, table, false);
        CHECK(without_notes.has_value() && without_notes->size() < bytes->size());
        if (without_notes) {
            const ValueResult<StringTableData> no_notes =
                decode_string_table(false, *without_notes, true, false);
            CHECK(no_notes.has_value() && !no_notes->entries[0].has_dev_notes);
            if (no_notes) {
                const ValueResult<std::vector<std::uint8_t>> again =
                    encode_string_table(false, *no_notes, false);
                CHECK(again.has_value() && *again == *without_notes);
            }
        }
    }
    StringTableData no_editor;
    no_editor.table_namespace.text = "T";
    const ValueResult<std::vector<std::uint8_t>> minimal =
        encode_string_table(false, no_editor, true);
    CHECK(minimal.has_value());
    if (minimal) {
        const ValueResult<StringTableData> decoded =
            decode_string_table(false, *minimal, false, true);
        CHECK(decoded.has_value() && decoded->table_namespace.text == "T" &&
              !decoded->has_editor_data);
    }
}

void test_map_build_font_nav_parametric() {
    const std::array<std::uint8_t, 1> stripped{0x02U};
    const ValueResult<MapBuildDataRegistryOuter> stripped_decoded =
        decode_map_build_data_registry_outer(stripped);
    CHECK(stripped_decoded.has_value() && stripped_decoded->audio_visual_stripped &&
          !stripped_decoded->has_opaque_payload && stripped_decoded->consumed == 1U);
    const std::vector<std::uint8_t> payload{0x00U, 1U, 2U, 3U};
    const ValueResult<MapBuildDataRegistryOuter> outer =
        decode_map_build_data_registry_outer(payload);
    CHECK(outer.has_value() && !outer->audio_visual_stripped && outer->has_opaque_payload &&
          outer->opaque_payload_offset == 1U && outer->opaque_payload_size == 3U);
    if (outer) {
        const ValueResult<std::vector<std::uint8_t>> re =
            encode_map_build_data_registry_outer(*outer, std::span(payload).subspan(1U));
        CHECK(re.has_value() && *re == payload);
        CHECK(!encode_map_build_data_registry_outer(*stripped_decoded,
                                                    std::span(payload).subspan(1U)));
    }
    CHECK(!decode_map_build_data_registry_outer(std::span<const std::uint8_t>()));

    FontCharRemap remap;
    remap.entries = {{1U, 10U}, {0xFFFFU, 5U}};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes = encode_font_char_remap(swapped, remap);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<FontCharRemap> decoded = decode_font_char_remap(swapped, *bytes);
        CHECK(decoded.has_value() && decoded->entries == remap.entries &&
              decoded->consumed == bytes->size());
    }
    const std::array<std::uint8_t, 4> negative{0xFFU, 0xFFU, 0xFFU, 0xFFU};
    CHECK(!decode_font_char_remap(false, negative));

    NavCollisionHeaderWrite nav;
    nav.version = 4;
    nav.cooked = false;
    nav.dummy_guid = Guid{1, 2, 3, 4};
    nav.has_area_class = true;
    nav.area_class_ref = 9;
    const ValueResult<std::vector<std::uint8_t>> nav_bytes =
        encode_nav_collision_header(false, nav);
    CHECK(nav_bytes.has_value());
    if (nav_bytes) {
        const ValueResult<NavCollisionHeader> decoded =
            decode_nav_collision_header(false, *nav_bytes);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->magic_matched && decoded->version == 4 &&
                  decoded->dummy_guid == (Guid{1, 2, 3, 4}) && !decoded->cooked);
            CHECK(decoded->cooked_format_data.entries.empty());
            CHECK(decoded->has_area_class && decoded->area_class_ref == 9);
            CHECK(decoded->consumed == nav_bytes->size());
        }
    }
    NavCollisionHeaderWrite bad_nav = nav;
    bad_nav.has_area_class = false;
    CHECK(!encode_nav_collision_header(false, bad_nav));
    /* Legacy layout without magic preamble, version 1 has no AreaClass. */
    std::vector<std::uint8_t> legacy_nav;
    put_guid(legacy_nav, 7, 8, 9, 10);
    put_u32(legacy_nav, 0U);
    put_i32(legacy_nav, 0);
    const ValueResult<NavCollisionHeader> legacy_decoded =
        decode_nav_collision_header(false, legacy_nav);
    CHECK(legacy_decoded.has_value());
    if (legacy_decoded) {
        CHECK(!legacy_decoded->magic_matched && legacy_decoded->version == 1 &&
              legacy_decoded->dummy_guid == (Guid{7, 8, 9, 10}) &&
              !legacy_decoded->has_area_class && legacy_decoded->consumed == legacy_nav.size());
    }

    ParametricSurfaceData parametric;
    parametric.cad_kernel_raw_data = {1U, 2U, 3U};
    parametric.tech_soft_raw_data = {4U, 5U};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_parametric_surface_data(swapped, parametric);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<ParametricSurfaceData> decoded =
            decode_parametric_surface_data(swapped, *bytes, false);
        CHECK(decoded.has_value() &&
              decoded->cad_kernel_raw_data == parametric.cad_kernel_raw_data &&
              decoded->tech_soft_raw_data == parametric.tech_soft_raw_data &&
              decoded->consumed == bytes->size());
    }
    const std::array<std::uint8_t, 2> early_input{1U, 2U};
    const ValueResult<ParametricSurfaceData> early =
        decode_parametric_surface_data(false, early_input, true);
    CHECK(early.has_value() && early->consumed == 0U && early->cad_kernel_raw_data.empty() &&
          early->tech_soft_raw_data.empty());
    CHECK(!decode_parametric_surface_data(false, std::vector<std::uint8_t>{1U, 2U}, false));
}

void test_dialogue_sky_mesh_paint() {
    const std::vector<std::uint8_t> cooked = encode_dialogue_wave_cooked(false, true);
    const std::vector<std::uint8_t> uncooked = encode_dialogue_wave_cooked(false, false);
    CHECK(cooked.size() == 4U && uncooked.size() == 4U);
    const ValueResult<bool> decoded_cooked = decode_dialogue_wave_cooked(false, cooked, true);
    CHECK(decoded_cooked.has_value() && *decoded_cooked);
    const ValueResult<bool> decoded_uncooked = decode_dialogue_wave_cooked(false, uncooked, true);
    CHECK(!decoded_uncooked &&
          decoded_uncooked.error().category == ErrorCategory::unsupported_cooked);
    const ValueResult<bool> decoded_ok = decode_dialogue_wave_cooked(false, uncooked, false);
    CHECK(decoded_ok.has_value() && !*decoded_ok);
    CHECK(!decode_dialogue_wave_cooked(false, std::vector<std::uint8_t>{1U, 0U}, false));

    SkyAtmosphereStaticLightingGuid sky;
    sky.present = true;
    sky.value = Guid{1, 2, 3, 4};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_sky_atmosphere_static_lighting_guid(swapped, sky, true, true, true);
        CHECK(bytes.has_value() && bytes->size() == 16U);
        if (!bytes)
            continue;
        const ValueResult<SkyAtmosphereStaticLightingGuid> decoded =
            decode_sky_atmosphere_static_lighting_guid(swapped, *bytes, true, true, true);
        CHECK(decoded.has_value() && decoded->present && decoded->value == sky.value &&
              decoded->consumed == 16U);
    }
    SkyAtmosphereStaticLightingGuid absent;
    absent.present = false;
    const ValueResult<std::vector<std::uint8_t>> absent_bytes =
        encode_sky_atmosphere_static_lighting_guid(false, absent, true, false, true);
    CHECK(absent_bytes.has_value() && absent_bytes->empty());
    const ValueResult<SkyAtmosphereStaticLightingGuid> decoded_absent =
        decode_sky_atmosphere_static_lighting_guid(false, {}, true, false, true);
    CHECK(decoded_absent.has_value() && !decoded_absent->present && decoded_absent->consumed == 0U);
    CHECK(!encode_sky_atmosphere_static_lighting_guid(false, sky, true, false, true));
    const ValueResult<std::vector<std::uint8_t>> always_present =
        encode_sky_atmosphere_static_lighting_guid(false, sky, true, true, false);
    CHECK(always_present.has_value() && always_present->size() == 16U);

    StaticMeshComponentMeshPaintTail paint;
    paint.serialize_as_cooked_data = true;
    paint.texture_ref = 31;
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> bytes =
            encode_static_mesh_component_mesh_paint_tail(swapped, paint);
        CHECK(bytes.size() == 8U);
        const ValueResult<StaticMeshComponentMeshPaintTail> decoded =
            decode_static_mesh_component_mesh_paint_tail(swapped, bytes);
        CHECK(decoded.has_value() && decoded->serialize_as_cooked_data &&
              decoded->texture_ref == 31 && decoded->consumed == 8U);
    }
    CHECK(!decode_static_mesh_component_mesh_paint_tail(false, std::vector<std::uint8_t>(7U)));
}

void test_fbx_json() {
    FbxSceneImportData data;
    data.import_scene = true;
    data.create_folder_hierarchy = true;
    data.hierarchy_type = 2;
    data.blueprint_full_name = "BP_Test";
    data.force_front_x_axis = true;
    FbxSceneImportOption option;
    option.option_name = "OptA";
    option.import_scene = true;
    option.import_materials = true;
    option.import_translation = {1.0F, -2.5F, 3.25F};
    option.import_rotation = {10.0F, 20.0F, 30.0F};
    option.import_uniform_scale = 1.5F;
    option.normal_import_method = 1;
    option.normal_generation_method = 2;
    option.vertex_color_import_option = 3;
    option.vertex_override_color = {1U, 2U, 3U, 4U};
    option.static_mesh_lod_group = "LODGroup0";
    option.use_t0_as_ref_pose = true;
    option.import_morph_targets = true;
    option.overlapping_thresholds = {0.001F, 0.002F, 0.003F, 0.004F};
    option.material_base_path = "/Game/Materials";
    data.options.push_back(option);
    FbxMeshInfo mesh;
    mesh.name = "MeshA";
    mesh.unique_id = std::numeric_limits<std::uint64_t>::max();
    mesh.import_attribute = true;
    mesh.option_name = "OptA";
    mesh.is_skel_mesh = true;
    mesh.pivot_node_uid = 12U;
    mesh.lod_group = "LODGroup0";
    mesh.lod_level = 1;
    mesh.is_lod = true;
    data.mesh_info.push_back(mesh);
    FbxHierarchyNode node;
    node.node_name = "Root";
    node.unique_id = 1U;
    node.node_hierarchy_path = "Root";
    node.import_node = true;
    node.parent_unique_id = 0U;
    node.attribute_type = "Mesh";
    node.attribute_unique_id = 2U;
    FbxHierarchyMaterialInfo material;
    material.name = "MatA";
    material.hierarchy_path = "Root";
    material.unique_id = 3U;
    material.import_attribute = true;
    node.materials.push_back(material);
    data.hierarchy.push_back(node);

    const std::string json = encode_fbx_scene_import_json(data);
    CHECK(json.rfind("[{", 0U) == 0U);
    CHECK(json.find("\"bImportScene\":\"true\"") != std::string::npos);
    CHECK(json.find("\"BluePrintFullName\":\"BP_Test\"") != std::string::npos);
    CHECK(json.find("\"OptionName\":\"OptA\"") != std::string::npos);
    CHECK(json.find("\"ImportUniformScale\":\"1.500000\"") != std::string::npos);
    CHECK(
        json.find(
            "\"ImportTranslation\":{\"X\":\"1.000000\",\"Y\":\"-2.500000\",\"Z\":\"3.250000\"}") !=
        std::string::npos);
    CHECK(json.find("\"bUseT0AsRefPose\":\"true\"") != std::string::npos);
    CHECK(json.find("\"bImportMorph\":\"true\"") != std::string::npos);
    CHECK(json.find("\"UniqueId\":\"18446744073709551615\"") != std::string::npos);
    CHECK(json.find("\"OverlappingThresholds\":{\"ThresholdPosition\":\"0.001000\",") !=
          std::string::npos);

    const ValueResult<FbxSceneImportData> decoded = decode_fbx_scene_import_json(json);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->import_scene && decoded->create_folder_hierarchy &&
              decoded->hierarchy_type == 2 && decoded->blueprint_full_name == "BP_Test" &&
              decoded->force_front_x_axis);
        CHECK(decoded->options.size() == 1U);
        if (!decoded->options.empty()) {
            const FbxSceneImportOption& out = decoded->options[0];
            CHECK(out.option_name == "OptA" && out.import_scene && out.import_materials);
            CHECK(out.import_translation[0] == 1.0F && out.import_translation[1] == -2.5F &&
                  out.import_translation[2] == 3.25F);
            CHECK(out.import_rotation[0] == 10.0F && out.import_rotation[1] == 20.0F &&
                  out.import_rotation[2] == 30.0F);
            CHECK(out.import_uniform_scale == 1.5F);
            CHECK(out.vertex_override_color == (std::array<std::uint8_t, 4>{1U, 2U, 3U, 4U}));
            CHECK(out.static_mesh_lod_group == "LODGroup0");
            /* Writer emitted true, loader ignores and forces false. */
            CHECK(!out.use_t0_as_ref_pose);
            CHECK(out.import_morph_targets);
            CHECK(out.overlapping_thresholds[0] == 0.001F &&
                  out.overlapping_thresholds[2] == 0.003F);
            CHECK(out.material_base_path == "/Game/Materials");
        }
        CHECK(decoded->mesh_info.size() == 1U);
        if (!decoded->mesh_info.empty()) {
            CHECK(decoded->mesh_info[0].name == "MeshA" &&
                  decoded->mesh_info[0].unique_id == std::numeric_limits<std::uint64_t>::max() &&
                  decoded->mesh_info[0].option_name == "OptA" &&
                  decoded->mesh_info[0].pivot_node_uid == 12U &&
                  decoded->mesh_info[0].lod_level == 1 && decoded->mesh_info[0].is_lod);
        }
        CHECK(decoded->hierarchy.size() == 1U);
        if (!decoded->hierarchy.empty()) {
            CHECK(decoded->hierarchy[0].node_name == "Root" &&
                  decoded->hierarchy[0].unique_id == 1U &&
                  decoded->hierarchy[0].materials.size() == 1U &&
                  decoded->hierarchy[0].materials[0].name == "MatA" &&
                  decoded->hierarchy[0].materials[0].unique_id == 3U);
        }
    }
    const ValueResult<FbxSceneImportData> empty = decode_fbx_scene_import_json("");
    CHECK(empty.has_value() && !empty->import_scene && empty->options.empty());
    /* Option without OptionName is dropped; unlisted fields default. */
    const ValueResult<FbxSceneImportData> dropped = decode_fbx_scene_import_json(
        "[{\"bImportScene\":\"true\",\"FbxOptions\":[{\"bImportMaterials\":\"true\"},"
        "{\"OptionName\":\"Keep\",\"bImportLOD\":\"true\"}],\"MeshInfo\":[],\"Hierarchy\":[]}]");
    CHECK(dropped.has_value());
    if (dropped) {
        CHECK(dropped->options.size() == 1U && dropped->options[0].option_name == "Keep" &&
              dropped->options[0].import_lod && !dropped->options[0].import_materials);
    }
    CHECK(!decode_fbx_scene_import_json("{}"));
    CHECK(!decode_fbx_scene_import_json("[{},{}]"));
    CHECK(!decode_fbx_scene_import_json("[{\"bImportScene\":\"true\"}"));
    CHECK(!decode_fbx_scene_import_json("[{\"MeshInfo\":[{\"Name\":\"M\"}]}]"));
    CHECK(!decode_fbx_scene_import_json(
        "[{\"Hierarchy\":[{\"NodeName\":\"N\",\"UniqueId\":\"x\"}]}]"));
}

BulkRecordInfo residual_bulk(std::uint32_t flags, std::int64_t size) {
    BulkRecordInfo record;
    record.flags = flags;
    record.element_count = 1;
    record.size_on_disk = size;
    record.offset = 0;
    return record;
}

void test_curve_table_prefix() {
    CurveTablePrefix prefix;
    prefix.num_rows = 2;
    prefix.mode = CurveTableMode::simple_curves;
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_curve_table_prefix(swapped, prefix, true);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        CHECK(bytes->size() == 5U);
        std::vector<std::uint8_t> with_rows = *bytes;
        with_rows.insert(with_rows.end(), {1U, 2U, 3U});
        const ValueResult<CurveTablePrefix> decoded =
            decode_curve_table_prefix(swapped, with_rows, true);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->num_rows == 2 && decoded->mode == CurveTableMode::simple_curves &&
                  decoded->mode_byte_present && !decoded->legacy_mode_inferred);
            CHECK(decoded->rows_offset == 5U && decoded->rows_size == 3U &&
                  decoded->consumed == 5U);
        }
    }
    /* Pre-ShrinkCurveTableSize infers mode without consuming a mode byte. */
    std::vector<std::uint8_t> legacy;
    put_i32(legacy, 3);
    legacy.insert(legacy.end(), {9U, 8U, 7U});
    const ValueResult<CurveTablePrefix> legacy_decoded =
        decode_curve_table_prefix(false, legacy, false);
    CHECK(legacy_decoded.has_value());
    if (legacy_decoded) {
        CHECK(legacy_decoded->num_rows == 3 &&
              legacy_decoded->mode == CurveTableMode::rich_curves &&
              !legacy_decoded->mode_byte_present && legacy_decoded->legacy_mode_inferred &&
              legacy_decoded->rows_offset == 4U && legacy_decoded->rows_size == 3U);
    }
    std::vector<std::uint8_t> zero_legacy;
    put_i32(zero_legacy, 0);
    const ValueResult<CurveTablePrefix> empty_legacy =
        decode_curve_table_prefix(false, zero_legacy, false);
    CHECK(empty_legacy.has_value() && empty_legacy->mode == CurveTableMode::empty &&
          empty_legacy->legacy_mode_inferred);
    CurveTablePrefix bad_mode = prefix;
    bad_mode.mode = static_cast<CurveTableMode>(3);
    CHECK(!encode_curve_table_prefix(false, bad_mode, true));
    CurveTablePrefix legacy_rich;
    legacy_rich.num_rows = 1;
    legacy_rich.mode = CurveTableMode::rich_curves;
    CHECK(encode_curve_table_prefix(false, legacy_rich, false).has_value());
    legacy_rich.mode = CurveTableMode::simple_curves;
    CHECK(!encode_curve_table_prefix(false, legacy_rich, false));
    const std::vector<std::uint8_t> bad_row_count{0xFFU, 0xFFU, 0xFFU, 0xFFU};
    CHECK(!decode_curve_table_prefix(false, bad_row_count, true));
    const std::vector<std::uint8_t> invalid_mode{1U, 0U, 0U, 0U, 3U};
    CHECK(!decode_curve_table_prefix(false, invalid_mode, true));
}

void test_recast_nav_frames() {
    const std::vector<std::uint8_t> payload{1U, 2U, 3U, 4U};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> chunk =
            encode_recast_nav_mesh_data_chunk_frame(swapped, 7, payload);
        CHECK(chunk.has_value());
        if (!chunk)
            continue;
        CHECK(chunk->size() == 12U + payload.size());
        const ValueResult<RecastNavMeshDataChunkFrame> decoded =
            decode_recast_nav_mesh_data_chunk_frame(swapped, *chunk);
        CHECK(decoded.has_value() && decoded->nav_mesh_version == 7 && decoded->size_bytes == 4 &&
              decoded->payload_offset == 12U && decoded->payload_size == 4U &&
              decoded->consumed == chunk->size());

        const ValueResult<std::vector<std::uint8_t>> nav =
            encode_recast_nav_mesh_frame(swapped, 4U, payload);
        CHECK(nav.has_value());
        if (!nav)
            continue;
        CHECK(nav->size() == 8U + payload.size());
        const ValueResult<RecastNavMeshFrame> nav_decoded =
            decode_recast_nav_mesh_frame(swapped, *nav);
        CHECK(nav_decoded.has_value() && nav_decoded->nav_mesh_version == 4U &&
              nav_decoded->size_bytes == 4U && nav_decoded->payload_offset == 8U &&
              nav_decoded->consumed == nav->size());
    }
    std::vector<std::uint8_t> negative_chunk;
    put_i32(negative_chunk, 1);
    put_u64(negative_chunk, 0xFFFFFFFFFFFFFFFFULL);
    CHECK(!decode_recast_nav_mesh_data_chunk_frame(false, negative_chunk));
    std::vector<std::uint8_t> oversized_nav;
    put_u32(oversized_nav, 1U);
    put_u32(oversized_nav, 8U);
    oversized_nav.push_back(1U);
    CHECK(!decode_recast_nav_mesh_frame(false, oversized_nav));
    CHECK(!decode_recast_nav_mesh_data_chunk_frame(false, std::vector<std::uint8_t>(8U)));
}

void test_landscape_heightfield_tail() {
    const std::array<std::uint8_t, 3> editor_tail{1U, 2U, 3U};
    LandscapeHeightfieldCollisionTail uncooked;
    uncooked.cooked = false;
    const ValueResult<std::vector<std::uint8_t>> uncooked_bytes =
        encode_landscape_heightfield_collision_tail(false, uncooked, {}, editor_tail, false);
    CHECK(uncooked_bytes.has_value() && uncooked_bytes->size() == 7U);
    if (uncooked_bytes) {
        const ValueResult<LandscapeHeightfieldCollisionTail> decoded =
            decode_landscape_heightfield_collision_tail(false, *uncooked_bytes, false);
        CHECK(decoded.has_value() && !decoded->cooked && !decoded->has_bulk &&
              decoded->opaque_tail_offset == 4U && decoded->opaque_tail_size == 3U &&
              decoded->consumed == 7U);
    }
    LandscapeHeightfieldCollisionTail cooked;
    cooked.cooked = true;
    cooked.has_bulk = true;
    cooked.bulk = residual_bulk(bulk_flags::kForceInlinePayload, 2);
    const std::array<std::uint8_t, 2> inline_payload{8U, 9U};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_landscape_heightfield_collision_tail(swapped, cooked, inline_payload, {}, false);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<LandscapeHeightfieldCollisionTail> decoded =
            decode_landscape_heightfield_collision_tail(swapped, *bytes, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->cooked && decoded->has_bulk && decoded->has_inline_payload &&
                  decoded->inline_payload_size == 2U && decoded->opaque_tail_size == 0U);
        }
    }
    CHECK(!encode_landscape_heightfield_collision_tail(false, cooked, inline_payload, {}, true));
    CHECK(!decode_landscape_heightfield_collision_tail(
        false, uncooked_bytes.value_or(std::vector<std::uint8_t>()), true));
    CHECK(!encode_landscape_heightfield_collision_tail(false, cooked, inline_payload, editor_tail,
                                                       false));
    CHECK(!encode_landscape_heightfield_collision_tail(false, uncooked, inline_payload, {}, false));
}

void test_font_face_and_fbx_record() {
    FontFaceCookedPrefix prefix;
    prefix.has_cooked_bool = true;
    prefix.cooked = true;
    prefix.has_source_filename = true;
    prefix.source_filename = FString::from_ascii("font.ttf");
    const std::array<std::uint8_t, 2> tail{5U, 6U};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_font_face_cooked_prefix(swapped, prefix, tail, true);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<FontFaceCookedPrefix> decoded =
            decode_font_face_cooked_prefix(swapped, *bytes, true);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_cooked_bool && decoded->cooked && decoded->has_source_filename &&
                  decoded->source_filename.to_utf8() == "font.ttf");
            CHECK(decoded->opaque_tail_size == 2U);
        }
    }
    FontFaceCookedPrefix editor;
    editor.has_cooked_bool = true;
    editor.cooked = false;
    CHECK(!encode_font_face_cooked_prefix(false, editor, {}, true));
    std::vector<std::uint8_t> editor_bytes;
    put_u32(editor_bytes, 0U);
    CHECK(!decode_font_face_cooked_prefix(false, editor_bytes, true));
    CHECK(!decode_font_face_cooked_prefix(false, editor_bytes, false));
    CHECK(!decode_font_face_cooked_prefix(false, std::vector<std::uint8_t>(3U), true));

    FbxSceneImportData scene;
    scene.import_scene = true;
    scene.blueprint_full_name = "BP_Wrap";
    FbxSceneImportRecord record;
    record.has_json_string = true;
    record.has_scene_info = true;
    record.data = scene;
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_fbx_scene_import_record(swapped, record, true, false);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<FbxSceneImportRecord> decoded =
            decode_fbx_scene_import_record(swapped, *bytes, true, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_json_string && decoded->has_scene_info &&
                  decoded->data.import_scene && decoded->data.blueprint_full_name == "BP_Wrap" &&
                  decoded->consumed == bytes->size());
        }
    }
    FbxSceneImportRecord empty;
    const ValueResult<std::vector<std::uint8_t>> empty_bytes =
        encode_fbx_scene_import_record(false, empty, true, false);
    CHECK(empty_bytes.has_value());
    if (empty_bytes) {
        const ValueResult<FbxSceneImportRecord> decoded =
            decode_fbx_scene_import_record(false, *empty_bytes, true, false);
        CHECK(decoded.has_value() && decoded->has_json_string && !decoded->has_scene_info &&
              decoded->consumed == empty_bytes->size());
    }
    const ValueResult<std::vector<std::uint8_t>> filtered =
        encode_fbx_scene_import_record(false, record, true, true);
    CHECK(!filtered);
    const ValueResult<std::vector<std::uint8_t>> absent =
        encode_fbx_scene_import_record(false, empty, false, false);
    CHECK(absent.has_value() && absent->empty());
    const ValueResult<FbxSceneImportRecord> absent_decoded =
        decode_fbx_scene_import_record(false, std::array<std::uint8_t, 2>{1U, 2U}, false, false);
    CHECK(absent_decoded.has_value() && !absent_decoded->has_json_string &&
          absent_decoded->consumed == 0U);
    CHECK(!decode_fbx_scene_import_record(false, std::vector<std::uint8_t>(3U), true, false));
}

} // namespace

int main() {
    test_nne_versions();
    test_serialize_as_string_and_string_table();
    test_map_build_font_nav_parametric();
    test_dialogue_sky_mesh_paint();
    test_fbx_json();
    test_curve_table_prefix();
    test_recast_nav_frames();
    test_landscape_heightfield_tail();
    test_font_face_and_fbx_record();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.engine_residual_serializers\n";
        return 0;
    }
    return 1;
}
