// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/audio_assets.h>
#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/advanced/assets/static_mesh_reader.h>
#include <libuasset/advanced/assets/texture_readers.h>
#include <libuasset/advanced/package/name_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

#include "core/versioning.h"

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using Buffer = std::unique_ptr<uint8_t, decltype(&uasset_buffer_release)>;

unsigned GFailures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : uint32_t {
    N_NONE = 0,
    N_INT_PROPERTY = 1,
    N_TOP_FIELD = 2,
    N_LEGACY_COMPRESSION = 3
};

const char* const GNames[] = {"None", "IntProperty", "TopValue", "LegacyCompression"};

Owner make_package(bool swapped, uint32_t ue5) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = ue5;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    uint32_t index = 0U;
    for (const char* text : GNames)
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    return p;
}

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (size_t i = 0; i < 4U; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3U - i : i) * 8U)));
}

void i32(std::vector<uint8_t>& out, int32_t value, bool swapped) {
    word(out, static_cast<uint32_t>(value), swapped);
}

void name_ref(std::vector<uint8_t>& out, uint32_t index, bool swapped) {
    word(out, index, swapped);
    word(out, 0U, swapped);
}

void append_none(std::vector<uint8_t>& out, bool swapped) {
    name_ref(out, N_NONE, swapped);
}

void append_root(std::vector<uint8_t>& out, bool swapped, uint32_t ue5) {
    (void)swapped;
    if (ue5 >= libuasset::ue5_version::kPropertyTagExtension)
        out.push_back(0U);
}

void append_marker(std::vector<uint8_t>& out, bool has_guid, const uint32_t words[4],
                   bool swapped) {
    i32(out, has_guid ? 1 : 0, swapped);
    if (has_guid) {
        for (size_t index = 0; index < 4U; ++index)
            word(out, words[index], swapped);
    }
}

void append_guid(std::vector<uint8_t>& out, const uint32_t words[4], bool swapped) {
    for (size_t index = 0; index < 4U; ++index)
        word(out, words[index], swapped);
}

bool equal_bytes(const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected) {
    return actual.size() == expected.size() &&
           (actual.empty() || std::memcmp(actual.data(), expected.data(), actual.size()) == 0);
}

std::vector<uint8_t> take_bytes(uint8_t*& data, size_t& size) {
    Buffer owner(data, uasset_buffer_release);
    std::vector<uint8_t> result;
    if (data != nullptr)
        result.assign(data, data + size);
    data = nullptr;
    size = 0U;
    return result;
}

void append_native_prefix_no_marker(std::vector<uint8_t>& expected, bool swapped, uint32_t ue5) {
    append_root(expected, swapped, ue5);
    append_none(expected, swapped);
}

void test_texture_export_writer() {
    const uint8_t opaque[] = {0xAAU, 0xBBU};
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1018U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        uasset_texture_export_write_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.is_texture2d = 1U;
        desc.global_strip_flags = 0x85U;
        desc.class_strip_flags = 0x3CU;
        desc.opaque_tail = opaque;
        desc.opaque_tail_size = sizeof(opaque);
        uint8_t* raw = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_encode_texture_export_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        append_native_prefix_no_marker(expected, swapped, 1018U);
        append_marker(expected, false, nullptr, swapped);
        expected.push_back(0x85U);
        expected.push_back(0x3CU);
        i32(expected, 0, swapped);
        expected.insert(expected.end(), opaque, opaque + sizeof(opaque));
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        // Base UTexture has no bCooked bool; non-CDO CDO marker omission.
        desc.is_texture2d = 0U;
        desc.is_class_default_object = 1U;
        desc.opaque_tail_size = 0U;
        desc.opaque_tail = nullptr;
        CHECK(uasset_package_encode_texture_export_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        expected.clear();
        append_root(expected, swapped, 1018U);
        append_none(expected, swapped);
        expected.push_back(0x85U);
        expected.push_back(0x3CU);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    // UE5 1010 omits root class-control byte.
    Owner old = make_package(false, 1010U);
    if (old) {
        uasset_texture_export_write_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.is_texture2d = 1U;
        uint8_t* raw = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_encode_texture_export_payload(old.get(), &desc, &raw, &size,
                                                           nullptr) == UASSET_OK);
        std::vector<uint8_t> expected;
        append_none(expected, false);
        append_marker(expected, false, nullptr, false);
        expected.push_back(0U);
        expected.push_back(0U);
        i32(expected, 0, false);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    Owner p = make_package(false, 1018U);
    if (p) {
        uasset_texture_export_write_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.is_texture2d = 1U;
        desc.exposed_to_cooked_path = 1U;
        uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
        size_t size = 77U;
        uasset_error error{};
        CHECK(uasset_package_encode_texture_export_payload(p.get(), &desc, &raw, &size, &error) ==
                  UASSET_ERROR_UNSUPPORTED_COOKED &&
              raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
        desc.exposed_to_cooked_path = 0U;
        desc.opaque_tail_size = 1U;
        desc.opaque_tail = nullptr;
        CHECK(uasset_package_encode_texture_export_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        desc.opaque_tail_size = 0U;
        desc.is_texture2d = 2U;
        CHECK(uasset_package_encode_texture_export_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        desc.is_texture2d = 1U;
        desc.struct_size = 1U;
        CHECK(uasset_package_encode_texture_export_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        desc.struct_size = sizeof(desc);
        p->package.summary.package_flags |= libuasset::package_flags::kCooked;
        CHECK(uasset_package_encode_texture_export_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
}

void test_static_mesh_export_writer() {
    const uint8_t opaque[] = {0x11U, 0x22U, 0x33U};
    const uint32_t guid_words[4]{0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1018U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        for (const uint8_t has_nav : {0U, 1U}) {
            uasset_static_mesh_export_write_desc desc{};
            desc.struct_size = sizeof(desc);
            desc.body_setup_ref = -3;
            desc.nav_collision_ref = has_nav ? -7 : 0;
            for (size_t i = 0; i < 4U; ++i)
                desc.lighting_guid_words[i] = guid_words[i];
            desc.global_strip_flags = 0x0FU;
            desc.class_strip_flags = 0xA5U;
            desc.has_nav_collision_ref = has_nav;
            desc.opaque_tail = opaque;
            desc.opaque_tail_size = sizeof(opaque);
            uint8_t* raw = nullptr;
            size_t size = 0U;
            CHECK(uasset_package_encode_static_mesh_export_payload(p.get(), &desc, &raw, &size,
                                                                   nullptr) == UASSET_OK);
            std::vector<uint8_t> expected;
            append_root(expected, swapped, 1018U);
            append_none(expected, swapped);
            append_marker(expected, false, nullptr, swapped);
            expected.push_back(0x0FU);
            expected.push_back(0xA5U);
            i32(expected, 0, swapped);
            i32(expected, -3, swapped);
            if (has_nav)
                i32(expected, -7, swapped);
            append_guid(expected, guid_words, swapped);
            expected.insert(expected.end(), opaque, opaque + sizeof(opaque));
            CHECK(equal_bytes(take_bytes(raw, size), expected));
        }
    }
    Owner p = make_package(false, 1018U);
    if (p) {
        uasset_static_mesh_export_write_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.nav_collision_ref = 1;
        uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
        size_t size = 77U;
        uasset_error error{};
        CHECK(uasset_package_encode_static_mesh_export_payload(
                  p.get(), &desc, &raw, &size, &error) == UASSET_ERROR_INVALID_ARGUMENT &&
              raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
        desc.nav_collision_ref = 0;
        desc.opaque_tail_size = 1U;
        CHECK(uasset_package_encode_static_mesh_export_payload(
                  p.get(), &desc, &raw, &size, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        desc.opaque_tail_size = 0U;
        desc.has_nav_collision_ref = 2U;
        CHECK(uasset_package_encode_static_mesh_export_payload(
                  p.get(), &desc, &raw, &size, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_audio_export_writer() {
    const uint32_t data_guid[4]{0x01020304U, 0x05060708U, 0x090A0B0CU, 0x0D0E0F10U};
    for (const bool swapped : {false, true}) {
        std::vector<uint8_t> payload;
        word(payload, 1U, swapped);
        word(payload, 0U, swapped);
        word(payload, 0U, swapped);
        for (size_t index = 0U; index < 8U; ++index)
            payload.push_back(0U);
        Owner p = make_package(swapped, 1018U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        // USoundWave with unknown high flag bits and no legacy FName.
        const uint32_t flags = 0x8000001AU;
        uasset_sound_wave_export_write_desc wave{};
        wave.struct_size = sizeof(wave);
        wave.flags = flags;
        for (size_t i = 0; i < 4U; ++i)
            wave.compressed_data_guid_words[i] = data_guid[i];
        wave.opaque_payload = payload.data();
        wave.opaque_payload_size = payload.size();
        uint8_t* raw = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_encode_sound_wave_export_payload(p.get(), &wave, &raw, &size,
                                                              nullptr) == UASSET_OK);
        std::vector<uint8_t> expected;
        append_root(expected, swapped, 1018U);
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        word(expected, flags, swapped);
        expected.insert(expected.end(), payload.begin(), payload.end());
        append_guid(expected, data_guid, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        // Legacy compression FName gate and CDO (no marker).
        wave.has_legacy_compression_name = 1U;
        wave.legacy_compression_name = {N_LEGACY_COMPRESSION, 1};
        wave.is_class_default_object = 1U;
        CHECK(uasset_package_encode_sound_wave_export_payload(p.get(), &wave, &raw, &size,
                                                              nullptr) == UASSET_OK);
        expected.clear();
        append_root(expected, swapped, 1018U);
        append_none(expected, swapped);
        word(expected, flags, swapped);
        word(expected, N_LEGACY_COMPRESSION, swapped);
        word(expected, 1U, swapped);
        expected.insert(expected.end(), payload.begin(), payload.end());
        append_guid(expected, data_guid, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        // USoundCue without and with strip/graph prefix.
        uasset_sound_cue_export_write_desc cue{};
        cue.struct_size = sizeof(cue);
        cue.opaque_tail = payload.data();
        cue.opaque_tail_size = payload.size();
        CHECK(uasset_package_encode_sound_cue_export_payload(p.get(), &cue, &raw, &size, nullptr) ==
              UASSET_OK);
        expected.clear();
        append_root(expected, swapped, 1018U);
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        expected.insert(expected.end(), payload.begin(), payload.end());
        CHECK(equal_bytes(take_bytes(raw, size), expected));
        cue.has_strip_and_graph_gate = 1U;
        cue.global_strip_flags = 0x04U;
        cue.class_strip_flags = 0xA5U;
        cue.sound_cue_graph_ref = -2;
        CHECK(uasset_package_encode_sound_cue_export_payload(p.get(), &cue, &raw, &size, nullptr) ==
              UASSET_OK);
        expected.clear();
        append_root(expected, swapped, 1018U);
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        expected.push_back(0x04U);
        expected.push_back(0xA5U);
        i32(expected, -2, swapped);
        expected.insert(expected.end(), payload.begin(), payload.end());
        CHECK(equal_bytes(take_bytes(raw, size), expected));
        cue.global_strip_flags = 0x05U;
        cue.sound_cue_graph_ref = 0;
        CHECK(uasset_package_encode_sound_cue_export_payload(p.get(), &cue, &raw, &size, nullptr) ==
              UASSET_OK);
        expected.clear();
        append_root(expected, swapped, 1018U);
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        expected.push_back(0x05U);
        expected.push_back(0xA5U);
        expected.insert(expected.end(), payload.begin(), payload.end());
        CHECK(equal_bytes(take_bytes(raw, size), expected));
        cue.sound_cue_graph_ref = -2;
        CHECK(uasset_package_encode_sound_cue_export_payload(p.get(), &cue, &raw, &size, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    Owner p = make_package(false, 1018U);
    if (!p)
        return;
    uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
    size_t size = 77U;
    uasset_error error{};
    uasset_sound_wave_export_write_desc wave{};
    wave.struct_size = sizeof(wave);
    wave.flags = 1U; /* cooked bit */
    CHECK(uasset_package_encode_sound_wave_export_payload(p.get(), &wave, &raw, &size, &error) ==
              UASSET_ERROR_UNSUPPORTED_COOKED &&
          raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
    wave.flags = 0U;
    wave.legacy_compression_name = {N_LEGACY_COMPRESSION, 0};
    CHECK(uasset_package_encode_sound_wave_export_payload(p.get(), &wave, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    wave.legacy_compression_name = {999, 0};
    wave.has_legacy_compression_name = 1U;
    CHECK(uasset_package_encode_sound_wave_export_payload(p.get(), &wave, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    wave.has_legacy_compression_name = 0U;
    wave.legacy_compression_name = {0, 0};
    wave.opaque_payload = nullptr;
    wave.opaque_payload_size = 1U;
    CHECK(uasset_package_encode_sound_wave_export_payload(p.get(), &wave, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_sound_cue_export_write_desc cue{};
    cue.struct_size = sizeof(cue);
    cue.sound_cue_graph_ref = 1;
    CHECK(uasset_package_encode_sound_cue_export_payload(p.get(), &cue, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    cue.sound_cue_graph_ref = 0;
    cue.has_strip_and_graph_gate = 1U;
    cue.opaque_tail = nullptr;
    cue.opaque_tail_size = 1U;
    CHECK(uasset_package_encode_sound_cue_export_payload(p.get(), &cue, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_material_record_codecs() {
    const uint8_t block0[] = {1U, 2U, 3U};
    const uint8_t block2[] = {4U, 5U};
    const uint8_t* blocks[3]{block0, nullptr, block2};
    const size_t sizes[3]{sizeof(block0), 0U, sizeof(block2)};
    for (const bool swapped : {false, true}) {
        uint8_t* raw = nullptr;
        size_t size = 0U;
        CHECK(uasset_material_shader_maps_encode(swapped ? 1U : 0U, blocks, sizes, 3U, &raw, &size,
                                                 nullptr) == UASSET_OK);
        std::vector<uint8_t> expected;
        i32(expected, 3, swapped);
        i32(expected, 3, swapped);
        expected.insert(expected.end(), block0, block0 + sizeof(block0));
        i32(expected, 0, swapped);
        i32(expected, 2, swapped);
        expected.insert(expected.end(), block2, block2 + sizeof(block2));
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        uasset_expression_input_write_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.expression_ref = -3;
        desc.output_index = 2;
        desc.input_name = {N_LEGACY_COMPRESSION, 4};
        desc.mask = 1;
        desc.mask_r = 2;
        desc.mask_g = 3;
        desc.mask_b = 4;
        desc.mask_a = 5;
        desc.pins_store_fname = 1U;
        CHECK(uasset_expression_input_prefix_encode(swapped ? 1U : 0U, &desc, &raw, &size,
                                                    nullptr) == UASSET_OK);
        expected.clear();
        i32(expected, -3, swapped);
        i32(expected, 2, swapped);
        word(expected, N_LEGACY_COMPRESSION, swapped);
        word(expected, 4U, swapped);
        for (int32_t mask : {1, 2, 3, 4, 5})
            i32(expected, mask, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        const uint8_t tail[] = {0xDEU, 0xADU};
        desc = {};
        desc.struct_size = sizeof(desc);
        desc.expression_ref = 7;
        desc.output_index = -1;
        desc.material_input = 1U;
        desc.use_constant = 1U;
        desc.opaque_tail = tail;
        desc.opaque_tail_size = sizeof(tail);
        CHECK(uasset_expression_input_prefix_encode(swapped ? 1U : 0U, &desc, &raw, &size,
                                                    nullptr) == UASSET_OK);
        expected.clear();
        i32(expected, 7, swapped);
        i32(expected, -1, swapped);
        for (int32_t mask : {0, 0, 0, 0, 0})
            i32(expected, mask, swapped);
        i32(expected, 1, swapped);
        expected.insert(expected.end(), tail, tail + sizeof(tail));
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
    size_t size = 77U;
    uasset_error error{};
    CHECK(uasset_material_shader_maps_encode(2U, blocks, sizes, 3U, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
    CHECK(uasset_material_shader_maps_encode(0U, nullptr, sizes, 1U, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    const size_t huge[1]{static_cast<size_t>(std::numeric_limits<int32_t>::max()) + 1U};
    const uint8_t* huge_blocks[1]{block0};
    CHECK(uasset_material_shader_maps_encode(0U, huge_blocks, huge, 1U, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_material_shader_maps_encode(0U, nullptr, nullptr, (1U << 20) + 1U, &raw, &size,
                                             &error) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_expression_input_write_desc expr{};
    expr.struct_size = sizeof(expr);
    expr.opaque_tail_size = 1U;
    CHECK(uasset_expression_input_prefix_encode(0U, &expr, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    expr.opaque_tail_size = 0U;
    expr.material_input = 1U;
    expr.opaque_tail_size = 1U;
    expr.opaque_tail = nullptr;
    CHECK(uasset_expression_input_prefix_encode(0U, &expr, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    expr.opaque_tail_size = 0U;
    expr.use_constant = 2U;
    CHECK(uasset_expression_input_prefix_encode(0U, &expr, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
}

void test_material_cached_and_bool_records() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1018U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        std::vector<uint8_t> cached_none;
        append_none(cached_none, swapped);
        // Gate clear emits no bytes but succeeds with released-safe allocation.
        uint8_t* raw = nullptr;
        size_t size = 99U;
        CHECK(uasset_package_encode_material_cached_stream(p.get(), 0U, 0U, nullptr, 0U, &raw,
                                                           &size, nullptr) == UASSET_OK);
        CHECK(size == 0U);
        Buffer empty_owner(raw, uasset_buffer_release);
        raw = nullptr;
        size = 0U;
        CHECK(uasset_package_encode_material_cached_stream(p.get(), 1U, 0U, nullptr, 0U, &raw,
                                                           &size, nullptr) == UASSET_OK);
        std::vector<uint8_t> expected;
        i32(expected, 0, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
        raw = nullptr;
        size = 0U;
        CHECK(uasset_package_encode_material_cached_stream(p.get(), 1U, 1U, cached_none.data(),
                                                           cached_none.size(), &raw, &size,
                                                           nullptr) == UASSET_OK);
        expected.clear();
        i32(expected, 1, swapped);
        append_none(expected, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    Owner error_package = make_package(false, 1018U);
    CHECK(error_package != nullptr);
    if (!error_package)
        return;
    std::vector<uint8_t> cached_none;
    append_none(cached_none, false);
    uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
    size_t size = 77U;
    uasset_error error{};
    CHECK(uasset_package_encode_material_cached_stream(error_package.get(), 0U, 1U, nullptr, 0U,
                                                       &raw, &size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_encode_material_cached_stream(error_package.get(), 1U, 1U, nullptr, 0U,
                                                       &raw, &size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    std::vector<uint8_t> trailing = cached_none;
    trailing.push_back(0U);
    CHECK(uasset_package_encode_material_cached_stream(error_package.get(), 1U, 1U, trailing.data(),
                                                       trailing.size(), &raw, &size,
                                                       &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
    // Standalone bForceNaniteUsage bool and legacy FColor word encoders.
    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        uint8_t out[4]{0xEEU, 0xEEU, 0xEEU, 0xEEU};
        CHECK(uasset_material_force_nanite_usage_encode(swapped, 1U, out, sizeof(out), nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        i32(expected, 1, swapped != 0U);
        CHECK(std::memcmp(out, expected.data(), 4U) == 0);
        CHECK(uasset_material_expression_legacy_color_encode(swapped, 0x11223344U, out, sizeof(out),
                                                             nullptr) == UASSET_OK);
        expected.clear();
        word(expected, 0x11223344U, swapped != 0U);
        CHECK(std::memcmp(out, expected.data(), 4U) == 0);
        out[0] = 0xAAU;
        CHECK(uasset_material_force_nanite_usage_encode(swapped, 2U, out, sizeof(out), nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              out[0] == 0xAAU);
    }
    uint8_t untouched[4]{1U, 2U, 3U, 4U};
    CHECK(uasset_material_force_nanite_usage_encode(2U, 1U, untouched, sizeof(untouched), &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          untouched[0] == 1U);
    CHECK(uasset_material_expression_legacy_color_encode(0U, 7U, untouched, 3U, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          untouched[0] == 1U);
}
} // namespace

int main() {
    test_texture_export_writer();
    test_static_mesh_export_writer();
    test_audio_export_writer();
    test_material_record_codecs();
    test_material_cached_and_bool_records();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}
