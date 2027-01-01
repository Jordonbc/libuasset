// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

namespace libuasset {

/** FOptTexturePlatformData metadata. */
struct TextureOptData {
    std::uint32_t ext_data = 0U;
    std::uint32_t num_mips_in_tail = 0U;
};

/** Optional CPU-copy shared image metadata and raw bytes. */
struct TextureCpuCopy {
    std::int32_t size_x = 0;
    std::int32_t size_y = 0;
    std::int32_t num_slices = 0;
    std::uint8_t format = 0U;
    bool gamma_space = false;
    std::vector<std::uint8_t> raw_data;
};

/** One FTexture2DMipMap entry. */
struct Texture2DMipMap {
    bool has_bulk = false;
    BulkRecordInfo bulk;
    bool has_inline_payload = false;
    std::uint64_t inline_payload_offset = 0U;
    std::uint64_t inline_payload_size = 0U;
    std::int32_t size_x = 0;
    std::int32_t size_y = 0;
    std::int32_t size_z = 0;
    bool has_editor_region = false;
    std::uint8_t file_region_type = 0U;
    bool paged_to_derived_data = false;
};

/** One VirtualTexture chunk metadata record (excluding codec/bytecode internals). */
struct VirtualTextureChunkMetadata {
    std::array<std::uint8_t, 20> bulk_data_hash{};
    std::uint32_t size_in_bytes = 0U;
    std::uint32_t codec_payload_size = 0U;
    std::vector<std::uint8_t> layer_codecs;
    std::vector<std::uint32_t> layer_codec_payload_offsets;
    BulkRecordInfo bulk;
    bool has_inline_payload = false;
    std::uint64_t inline_payload_offset = 0U;
    std::uint64_t inline_payload_size = 0U;
    bool has_derived_data_key = false;
    std::string derived_data_key;
};

/** Decoded VirtualTexture built-data chunk metadata framing. */
struct VirtualTextureChunkMetadataList {
    std::int32_t num_chunks = 0;
    std::vector<VirtualTextureChunkMetadata> chunks;
    std::size_t consumed = 0U;
};

/** Options controlling UTexture2D platform-data branch decoding. */
struct TexturePlatformDecodeOptions {
    bool cooked = false;
    bool serialize_mip_data = false;
    bool editor_non_filtered = false;
    bool has_opt_data = false;
    bool has_cpu_copy = false;
    bool has_virtual_built_data = false;
    std::uint32_t layer_count_for_vt_chunks = 0U;
    bool vt_chunks_cooked = false;
    ParseLimits limits{};
};

/** Decoded UTexture2D FTexturePlatformData. */
struct TexturePlatformData {
    bool cooked = false;
    bool using_derived_data = false;
    bool derived_branch = false;
    bool is_virtual_derived = false;
    /** First MipSizeX/Y/Z triplet preceding bIsVirtual. */
    std::int32_t mip_size_x = 0;
    std::int32_t mip_size_y = 0;
    std::int32_t mip_size_z = 0;
    bool has_derived_tail = false;
    /** Second MipSizeX/Y/Z triplet written after bIsVirtual for non-virtual derived data. */
    std::int32_t derived_mip_size_x = 0;
    std::int32_t derived_mip_size_y = 0;
    std::int32_t derived_mip_size_z = 0;
    std::uint64_t derived_tail_offset = 0U;
    std::int32_t size_x = 0;
    std::int32_t size_y = 0;
    std::uint32_t packed_data = 0U;
    bool has_opt_data = false;
    TextureOptData opt_data;
    std::string pixel_format;
    bool has_cpu_copy = false;
    TextureCpuCopy cpu_copy;
    bool has_first_mip_to_serialize = false;
    std::int32_t first_mip_to_serialize = 0;
    std::int32_t num_mips = 0;
    std::vector<Texture2DMipMap> mips;
    bool is_virtual = false;
    bool has_virtual_chunks = false;
    VirtualTextureChunkMetadataList virtual_chunks;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
    std::size_t consumed = 0U;
};

/** Decodes UTexture2D post-bCooked/bSerializeMipData FTexturePlatformData order. */
ValueResult<TexturePlatformData>
decode_texture_platform_data(bool swapped, std::span<const std::uint8_t> bytes,
                             const TexturePlatformDecodeOptions& options,
                             const char* section = "texture-conformance");

/** Encodes UTexture2D FTexturePlatformData fields in documented order. */
ValueResult<std::vector<std::uint8_t>>
encode_texture_platform_data(bool swapped, const TexturePlatformData& data,
                             const TexturePlatformDecodeOptions& options,
                             const char* section = "texture-conformance");

/** Decodes a VirtualTexture chunk metadata list (no codec payload decoding). */
ValueResult<VirtualTextureChunkMetadataList> decode_virtual_texture_chunk_metadata(
    bool swapped, std::span<const std::uint8_t> bytes, bool cooked, std::uint32_t layer_count,
    const ParseLimits& limits = ParseLimits{}, const char* section = "texture-conformance");

/** Encodes a VirtualTexture chunk metadata list. */
ValueResult<std::vector<std::uint8_t>>
encode_virtual_texture_chunk_metadata(bool swapped, const VirtualTextureChunkMetadataList& list,
                                      bool cooked, const ParseLimits& limits = ParseLimits{},
                                      const char* section = "texture-conformance");

/** Decodes UTexture2D platform data branch including cooked placeholder handling. */
struct Texture2DPlatformPrefix {
    bool cooked = false;
    bool serialize_mip_data = false;
    bool has_cooked_placeholder = false;
    TexturePlatformData platform;
    std::size_t consumed = 0U;
};

/**
 * Decodes UTexture2D platform branch after bSerializeMipData, including the
 * fixed 15-byte all-zero cooked placeholder and FTexturePlatformData order.
 */
ValueResult<Texture2DPlatformPrefix> decode_texture2d_platform_branch(
    bool swapped, std::span<const std::uint8_t> bytes, bool cooked, bool serialize_mip_data,
    const TexturePlatformDecodeOptions& options, const char* section = "texture-conformance");

} // namespace libuasset
