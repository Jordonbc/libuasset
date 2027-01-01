// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "assets/asset_wire_codecs.h"
#include "assets/material_field_decode.h"
#include "assets/material_record_codec.h"
#include "format/binary_io.h"
#include "package/package.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::ValueResult;
using namespace libuasset::asset_wire;

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = (swapped ? 3U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_name(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number,
                 bool swapped) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

void append_guid_word(std::uint32_t out[4], std::uint32_t value) {
    out[0] = value;
    out[1] = value + 1U;
    out[2] = value + 2U;
    out[3] = value + 3U;
}

void test_shader_maps_roundtrip_both_orders() {
    for (const bool swapped : {false, true}) {
        const std::uint8_t block_a[] = {'A', 'B', 'C'};
        const std::uint8_t block_b[] = {'D', 'E'};
        const std::vector<std::span<const std::uint8_t>> blocks = {
            std::span<const std::uint8_t>(block_a, sizeof(block_a)),
            std::span<const std::uint8_t>(block_b, sizeof(block_b))};
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_material_shader_maps(swapped, blocks, libuasset::ParseLimits{}, "test-wire");
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        std::vector<std::uint8_t> expected;
        append_i32(expected, 2, swapped);
        append_i32(expected, 3, swapped);
        expected.insert(expected.end(), block_a, block_a + sizeof(block_a));
        append_i32(expected, 2, swapped);
        expected.insert(expected.end(), block_b, block_b + sizeof(block_b));
        CHECK(*encoded == expected);
        expected.push_back(0x7FU); /* trailing opaque bytes */
        const ValueResult<ShaderMapsDecodeResult> decoded =
            decode_material_shader_maps(swapped, expected, libuasset::ParseLimits{}, "test-wire");
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->block_count == 2U);
            CHECK(decoded->blocks.size() == 2U);
            CHECK(decoded->blocks[0].offset == 8U && decoded->blocks[0].size == 3U);
            CHECK(decoded->blocks[1].offset == 15U && decoded->blocks[1].size == 2U);
            CHECK(decoded->consumed == 17U);
        }
    }
}

void test_shader_maps_malformed() {
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, -1, false);
        const ValueResult<ShaderMapsDecodeResult> decoded =
            decode_material_shader_maps(false, bytes, libuasset::ParseLimits{}, "test-wire");
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == ErrorCategory::malformed_structure);
            CHECK(std::string(decoded.error().message) == "Shader map resource count is invalid");
        }
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1, false);
        append_i32(bytes, 5, false);
        bytes.push_back(0x01U);
        const ValueResult<ShaderMapsDecodeResult> decoded =
            decode_material_shader_maps(false, bytes, libuasset::ParseLimits{}, "test-wire");
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(std::string(decoded.error().message) ==
                  "Shader map resource bytes are truncated");
        }
    }
    {
        libuasset::ParseLimits limits;
        limits.max_container_elements = 0U;
        const std::vector<std::span<const std::uint8_t>> blocks = {std::span<const std::uint8_t>()};
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_material_shader_maps(false, blocks, limits, "test-wire");
        CHECK(!encoded.has_value());
        if (!encoded) {
            CHECK(encoded.error().category == ErrorCategory::invalid_argument);
        }
        // Decode must honour the same caller limit.
        std::vector<std::uint8_t> one_entry;
        append_i32(one_entry, 1, false);
        append_i32(one_entry, 0, false);
        const ValueResult<ShaderMapsDecodeResult> limited =
            decode_material_shader_maps(false, one_entry, limits, "test-wire");
        CHECK(!limited.has_value());
        if (!limited) {
            CHECK(limited.error().category == ErrorCategory::malformed_structure);
        }
    }
}

void test_expression_input_roundtrip_and_gates() {
    for (const bool swapped : {false, true}) {
        const std::uint8_t tail[] = {0xDEU, 0xADU};
        ExpressionInputWriteDesc desc;
        desc.expression_ref = 7;
        desc.output_index = -1;
        desc.input_name = NameRef{3, 2};
        desc.masks = {1, 2, 3, 4, 5};
        desc.pins_store_fname = true;
        desc.material_input = true;
        desc.use_constant = true;
        desc.opaque_tail = tail;
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_expression_input_prefix(swapped, desc, "test-wire");
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        std::vector<std::uint8_t> expected;
        append_i32(expected, 7, swapped);
        append_i32(expected, -1, swapped);
        append_name(expected, 3, 2, swapped);
        for (std::int32_t mask : {1, 2, 3, 4, 5})
            append_i32(expected, mask, swapped);
        append_i32(expected, 1, swapped);
        expected.insert(expected.end(), tail, tail + sizeof(tail));
        CHECK(*encoded == expected);
        const ValueResult<ExpressionInputPrefix> decoded =
            decode_expression_input_prefix(swapped, *encoded, true, true, "test-wire");
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->expression_ref == 7 && decoded->output_index == -1);
            CHECK(decoded->has_input_name && decoded->input_name.index == 3 &&
                  decoded->input_name.number == 2);
            CHECK(decoded->has_use_constant && decoded->use_constant);
            CHECK(decoded->opaque_tail_offset == encoded->size() - sizeof(tail));
            CHECK(decoded->consumed == decoded->opaque_tail_offset);
        }
    }
    ExpressionInputWriteDesc forbidden;
    forbidden.material_input = false;
    forbidden.use_constant = true;
    CHECK(!encode_expression_input_prefix(false, forbidden, "test-wire").has_value());
}

void test_static_mesh_prefix_and_tail() {
    for (const bool swapped : {false, true}) {
        StaticMeshNativeWriteDesc desc;
        desc.global_strip_flags = 0x87U;
        desc.class_strip_flags = 0x81U;
        desc.body_setup_ref = -3;
        desc.has_nav_collision_ref = true;
        desc.nav_collision_ref = 4;
        append_guid_word(desc.lighting_guid_words.data(), 0x01020304U);
        const std::uint8_t tail[] = {0x77U, 0x88U};
        desc.opaque_tail = tail;
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_static_mesh_native_tail(swapped, desc, "test-wire");
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        const ValueResult<StaticMeshPrefix> decoded =
            decode_static_mesh_prefix(swapped, *encoded, true, "test-wire");
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->global_strip_flags == 0x87U && decoded->class_strip_flags == 0x81U);
            CHECK(decoded->editor_only_strip_flag == 1U && decoded->audio_visual_strip_flag == 1U &&
                  decoded->needed_for_cooking_strip_flag == 1U);
            CHECK(decoded->unknown_global_bits == 0x80U);
            CHECK(decoded->has_unknown_global_bits == 1U);
            CHECK(!decoded->b_cooked);
            CHECK(decoded->has_nav_collision_ref && decoded->body_setup_ref == -3 &&
                  decoded->nav_collision_ref == 4);
            CHECK(decoded->lighting_guid_words[0] == 0x01020304U &&
                  decoded->lighting_guid_words[3] == 0x01020307U);
            CHECK(decoded->consumed == encoded->size() - sizeof(tail));
        }
    }
    std::vector<std::uint8_t> truncated = {0x00U};
    const ValueResult<StaticMeshPrefix> decoded =
        decode_static_mesh_prefix(false, truncated, false, "test-wire");
    CHECK(!decoded.has_value());
    if (!decoded) {
        CHECK(decoded.error().category == ErrorCategory::malformed_structure);
        CHECK(std::string(decoded.error().message) == "StaticMesh strip flags are truncated");
    }
}

void test_sound_wave_and_cue_roundtrip() {
    for (const bool swapped : {false, true}) {
        SoundWaveNativeWriteDesc desc;
        desc.flags = 0x0000000EU;
        desc.has_legacy_compression_name = true;
        desc.legacy_compression_name = NameRef{2, 0};
        std::vector<std::uint8_t> payload;
        append_u32(payload, 1U, swapped);
        append_u32(payload, 0U, swapped);
        append_u32(payload, 0U, swapped);
        for (std::size_t index = 0U; index < 8U; ++index)
            payload.push_back(0U);
        desc.opaque_payload = payload;
        desc.compressed_data_guid_words = {1U, 2U, 3U, 4U};
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_sound_wave_native_tail(swapped, desc, "test-wire");
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        const ValueResult<SoundWaveNativeTail> decoded =
            decode_sound_wave_native_tail(swapped, *encoded, true, "test-wire");
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(!decoded->flags.is_cooked && decoded->flags.loading_behavior == 3U);
            CHECK(decoded->has_legacy_compression_name &&
                  decoded->legacy_compression_name.index == 2);
            CHECK(decoded->has_opaque_payload && decoded->opaque_payload_size == payload.size());
            CHECK(decoded->compressed_data_guid.a == 1U && decoded->compressed_data_guid.d == 4U);
        }
        desc.flags = 0x00000001U;
        CHECK(!encode_sound_wave_native_tail(swapped, desc, "test-wire"));
    }
}

void test_material_cached_stream_pair() {
    for (const bool swapped : {false, true}) {
        Package package;
        package.byte_swapped = swapped;
        package.summary.versions.ue4 = libuasset::kCurrentUE4Version;
        package.summary.versions.ue5 = libuasset::kCurrentUE5Version;

        libuasset::asset_write_detail::MaterialCachedStreamInput gate_off;
        const ValueResult<std::vector<std::uint8_t>> empty =
            libuasset::asset_write_detail::encode_material_cached_stream(package, gate_off,
                                                                         "test-wire");
        CHECK(empty.has_value() && empty->empty());

        libuasset::asset_write_detail::MaterialCachedStreamInput zero;
        zero.has_saved_cached_data_gate = true;
        const ValueResult<std::vector<std::uint8_t>> zero_bytes =
            libuasset::asset_write_detail::encode_material_cached_stream(package, zero,
                                                                         "test-wire");
        CHECK(zero_bytes.has_value());
        if (zero_bytes) {
            std::vector<std::uint8_t> expected;
            append_u32(expected, 0U, swapped);
            CHECK(*zero_bytes == expected);
            const ValueResult<MaterialCachedStreamDecode> decoded =
                decode_material_cached_stream(package, *zero_bytes, true, "test-wire");
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->has_saved_cached_data && !decoded->saved_cached_data &&
                      !decoded->has_cached_stream && decoded->consumed == 4U);
            }
        }
    }
}

} // namespace

int main() {
    test_shader_maps_roundtrip_both_orders();
    test_shader_maps_malformed();
    test_expression_input_roundtrip_and_gates();
    test_static_mesh_prefix_and_tail();
    test_sound_wave_and_cue_roundtrip();
    test_material_cached_stream_pair();
    if (GFailures == 0) {
        std::printf("[PASS] unit.serialization_archive_asset_wire\n");
        return 0;
    }
    std::fprintf(stderr, "%d serialization archive asset wire check(s) failed\n", GFailures);
    return 1;
}
