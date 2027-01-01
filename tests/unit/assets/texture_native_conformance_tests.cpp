// SPDX-License-Identifier: MPL-2.0

#include "assets/texture_conformance.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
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

BulkRecordInfo zero_mip_record() {
    BulkRecordInfo record;
    record.flags = bulk_flags::kPayloadAtEndOfFile;
    record.element_count = 0;
    record.size_on_disk = 0;
    record.offset = 0;
    return record;
}

void test_uncooked_platform_roundtrip() {
    TexturePlatformData data;
    data.cooked = false;
    data.size_x = 64;
    data.size_y = 32;
    data.packed_data = 0x00000005U;
    data.has_opt_data = true;
    data.opt_data = TextureOptData{0x12345678U, 3U};
    data.pixel_format = "PF_BC7";
    data.has_cpu_copy = true;
    data.cpu_copy.size_x = 2;
    data.cpu_copy.size_y = 2;
    data.cpu_copy.num_slices = 1;
    data.cpu_copy.format = 7U;
    data.cpu_copy.gamma_space = true;
    data.cpu_copy.raw_data = {1U, 2U, 3U, 4U};
    Texture2DMipMap mip;
    mip.has_bulk = true;
    mip.bulk = zero_mip_record();
    mip.size_x = 32;
    mip.size_y = 16;
    mip.size_z = 1;
    mip.has_editor_region = true;
    mip.file_region_type = 2U;
    mip.paged_to_derived_data = true;
    data.mips.push_back(mip);
    data.num_mips = 1;

    TexturePlatformDecodeOptions options;
    options.serialize_mip_data = true;
    options.editor_non_filtered = true;
    options.has_opt_data = true;
    options.has_cpu_copy = true;

    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_texture_platform_data(swapped, data, options);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<TexturePlatformData> decoded =
            decode_texture_platform_data(swapped, *bytes, options);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->size_x == 64 && decoded->size_y == 32);
        CHECK(decoded->packed_data == 0x00000005U);
        CHECK(decoded->has_opt_data && decoded->opt_data.ext_data == 0x12345678U &&
              decoded->opt_data.num_mips_in_tail == 3U);
        CHECK(decoded->pixel_format == "PF_BC7");
        CHECK(decoded->has_cpu_copy && decoded->cpu_copy.raw_data == data.cpu_copy.raw_data);
        CHECK(decoded->mips.size() == 1U && decoded->mips[0].size_x == 32 &&
              decoded->mips[0].file_region_type == 2U && decoded->mips[0].paged_to_derived_data);
        CHECK(!decoded->is_virtual);
        CHECK(decoded->consumed == bytes->size());
    }
}

void test_cooked_placeholder() {
    TexturePlatformDecodeOptions options;
    options.cooked = true;
    options.serialize_mip_data = false;
    TexturePlatformData data;
    data.cooked = true;
    data.size_x = 8;
    data.size_y = 8;
    data.pixel_format = "PF_B8G8R8A8";
    data.first_mip_to_serialize = 0;
    const ValueResult<std::vector<std::uint8_t>> bytes =
        encode_texture_platform_data(false, data, options);
    CHECK(bytes.has_value());
    if (!bytes)
        return;
    /* bUsingDerivedData (1) + 15-byte placeholder all zero. */
    CHECK(bytes->size() > 16U);
    CHECK((*bytes)[0] == 0U);
    for (std::size_t index = 1U; index < 16U; ++index) {
        CHECK((*bytes)[index] == 0U);
    }
    const ValueResult<TexturePlatformData> decoded =
        decode_texture_platform_data(false, *bytes, options);
    CHECK(decoded.has_value() && decoded->first_mip_to_serialize == 0 &&
          decoded->pixel_format == "PF_B8G8R8A8");

    /* A nonzero byte in the cooked pre-5.0 placeholder is malformed. */
    std::vector<std::uint8_t> bad = *bytes;
    bad[5] = 1U;
    CHECK(!decode_texture_platform_data(false, bad, options));

    /* Short cooked placeholder is malformed. */
    const std::vector<std::uint8_t> short_bytes = {0U, 1U, 2U, 3U};
    TexturePlatformDecodeOptions cooked = options;
    cooked.cooked = true;
    CHECK(!decode_texture_platform_data(false, short_bytes, cooked));
}

void test_derived_branch_prefix() {
    TexturePlatformDecodeOptions options;
    options.cooked = true;
    options.serialize_mip_data = false;
    TexturePlatformData data;
    data.cooked = true;
    data.using_derived_data = true;
    data.derived_branch = true;
    data.mip_size_x = 16;
    data.mip_size_y = 16;
    data.mip_size_z = 1;
    data.is_virtual_derived = true;
    const ValueResult<std::vector<std::uint8_t>> bytes =
        encode_texture_platform_data(false, data, options);
    CHECK(bytes.has_value());
    if (!bytes)
        return;
    /* bool8 + 3 int32 + bool32 = 17 bytes. */
    CHECK(bytes->size() == 17U);
    const ValueResult<TexturePlatformData> decoded =
        decode_texture_platform_data(false, *bytes, options);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->using_derived_data && decoded->derived_branch &&
              decoded->is_virtual_derived);
        CHECK(decoded->mip_size_x == 16 && decoded->mip_size_z == 1);
    }
}

void test_derived_branch_non_virtual_roundtrip() {
    TexturePlatformDecodeOptions options;
    options.cooked = true;
    options.serialize_mip_data = true;
    options.has_opt_data = true;
    TexturePlatformData data;
    data.cooked = true;
    data.using_derived_data = true;
    data.derived_branch = true;
    data.mip_size_x = 16;
    data.mip_size_y = 32;
    data.mip_size_z = 2;
    data.is_virtual_derived = false;
    data.derived_mip_size_x = 8;
    data.derived_mip_size_y = 4;
    data.derived_mip_size_z = 1;
    data.packed_data = 0x11223344U;
    data.has_opt_data = true;
    data.opt_data = TextureOptData{0xA1B2C3D4U, 5U};
    data.pixel_format = "PF_BC7";
    data.num_mips = 3;
    data.first_mip_to_serialize = 1;

    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_texture_platform_data(swapped, data, options);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<TexturePlatformData> decoded =
            decode_texture_platform_data(swapped, *bytes, options);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->using_derived_data && decoded->derived_branch &&
              !decoded->is_virtual_derived);
        /* Both documented MipSize triplets stay distinct; the second never overwrites the first. */
        CHECK(decoded->mip_size_x == 16 && decoded->mip_size_y == 32 && decoded->mip_size_z == 2);
        CHECK(decoded->derived_mip_size_x == 8 && decoded->derived_mip_size_y == 4 &&
              decoded->derived_mip_size_z == 1);
        CHECK(decoded->packed_data == 0x11223344U);
        CHECK(decoded->has_opt_data && decoded->opt_data.ext_data == 0xA1B2C3D4U &&
              decoded->opt_data.num_mips_in_tail == 5U);
        CHECK(decoded->pixel_format == "PF_BC7");
        CHECK(decoded->num_mips == 3 && decoded->first_mip_to_serialize == 1);
        CHECK(decoded->has_derived_tail && decoded->opaque_tail_size == 0U);
        CHECK(decoded->consumed == bytes->size());

        /* Any truncated derived-data header byte is malformed. */
        for (std::size_t length = 0U; length < bytes->size(); ++length) {
            const std::span<const std::uint8_t> truncated(*bytes);
            CHECK(!decode_texture_platform_data(swapped, truncated.first(length), options));
        }
    }
}

void test_vt_chunk_metadata() {
    VirtualTextureChunkMetadataList list;
    list.num_chunks = 2;
    for (std::uint32_t index = 0U; index < 2U; ++index) {
        VirtualTextureChunkMetadata chunk;
        for (std::size_t byte = 0U; byte < chunk.bulk_data_hash.size(); ++byte) {
            chunk.bulk_data_hash[byte] = static_cast<std::uint8_t>(index + byte);
        }
        chunk.size_in_bytes = 100U + index;
        chunk.codec_payload_size = 50U + index;
        chunk.layer_codecs = {0U, 1U};
        chunk.layer_codec_payload_offsets = {0U, 24U};
        chunk.bulk = zero_mip_record();
        chunk.has_derived_data_key = true;
        chunk.derived_data_key = "VTKey";
        list.chunks.push_back(chunk);
    }
    for (const bool cooked : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_virtual_texture_chunk_metadata(false, list, cooked);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<VirtualTextureChunkMetadataList> decoded =
            decode_virtual_texture_chunk_metadata(false, *bytes, cooked, 2U);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->num_chunks == 2 && decoded->chunks.size() == 2U);
        CHECK(decoded->chunks[0].size_in_bytes == 100U);
        CHECK(decoded->chunks[1].codec_payload_size == 51U);
        CHECK(decoded->chunks[0].layer_codecs.size() == 2U &&
              decoded->chunks[0].layer_codec_payload_offsets[1] == 24U);
        CHECK(decoded->chunks[0].bulk.flags == bulk_flags::kPayloadAtEndOfFile);
        if (!cooked) {
            CHECK(decoded->chunks[0].has_derived_data_key &&
                  decoded->chunks[0].derived_data_key == "VTKey");
        }
    }
    const std::vector<std::uint8_t> truncated = {1U, 0U, 0U, 0U, 1U};
    CHECK(!decode_virtual_texture_chunk_metadata(false, truncated, false, 1U));
    VirtualTextureChunkMetadataList mismatched = list;
    mismatched.chunks[0].layer_codec_payload_offsets.pop_back();
    CHECK(!encode_virtual_texture_chunk_metadata(false, mismatched, true));
    std::vector<std::uint8_t> truncated_payload =
        encode_virtual_texture_chunk_metadata(false, list, true).value();
    truncated_payload.pop_back();
    CHECK(!decode_virtual_texture_chunk_metadata(false, truncated_payload, true, 2U));
}

void test_platform_branch_wrapper() {
    TexturePlatformDecodeOptions options;
    TexturePlatformData data;
    data.size_x = 4;
    data.size_y = 4;
    data.pixel_format = "PF_R8G8B8A8";
    const ValueResult<std::vector<std::uint8_t>> bytes =
        encode_texture_platform_data(false, data, options);
    CHECK(bytes.has_value());
    if (!bytes)
        return;
    const ValueResult<Texture2DPlatformPrefix> branch =
        decode_texture2d_platform_branch(false, *bytes, false, false, options);
    CHECK(branch.has_value() && !branch->cooked && !branch->serialize_mip_data &&
          !branch->has_cooked_placeholder && branch->platform.size_x == 4);
}

} // namespace

int main() {
    test_uncooked_platform_roundtrip();
    test_cooked_placeholder();
    test_derived_branch_prefix();
    test_derived_branch_non_virtual_roundtrip();
    test_vt_chunk_metadata();
    test_platform_branch_wrapper();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.texture_native_conformance\n";
        return 0;
    }
    std::cerr << GFailures << " failure(s)\n";
    return 1;
}
