// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"

namespace libuasset {

/** Classified GlobalStripFlags values from the two-byte FStripDataFlags prefix. */
struct TextureStripFlags {
    /** Stored GlobalStripFlags byte. */
    std::uint8_t global_flags = 0;
    /** Stored ClassStripFlags byte. */
    std::uint8_t class_flags = 0;
    /** Nonzero when global bit 0 (editor-only) is set. */
    std::uint8_t editor_only = 0;
    /** Nonzero when global bit 1 (audio visual) is set. */
    std::uint8_t audio_visual = 0;
    /** Nonzero when global bit 2 (needed for cooking) is set. */
    std::uint8_t needed_for_cooking = 0;
    /** Stored global bits outside the documented low three bits. */
    std::uint8_t unknown_global = 0;
    /** Nonzero when unknown_global is nonzero. */
    std::uint8_t has_unknown_global = 0;
};

/** Decoded UTexture native prefix and opaque tail boundary. */
struct TextureNativePrefix {
    /** Decoded two-byte FStripDataFlags. */
    TextureStripFlags strip;
    /** Offset where opaque trailing bytes begin. */
    std::uint64_t opaque_tail_offset = 0;
    /** Byte count of opaque trailing bytes. */
    std::uint64_t opaque_tail_size = 0;
    /** Bytes consumed from the input prefix. */
    std::size_t consumed = 0;
};

/** Decoded UTexture2D native branch and opaque platform-block boundary. */
struct Texture2DNativePrefix {
    /** Decoded two-byte FStripDataFlags. */
    TextureStripFlags strip;
    /** Decoded generic bool bCooked. */
    std::uint8_t b_cooked = 0;
    /** Nonzero when the cooked branch was taken. */
    std::uint8_t has_cooked_branch = 0;
    /** Nonzero when bSerializeMipData was decoded. */
    std::uint8_t has_serialize_mip_data = 0;
    /** Decoded bSerializeMipData when has_serialize_mip_data is nonzero. */
    std::uint8_t serialize_mip_data = 0;
    /** Offset of the opaque cooked platform block relative to input start. */
    std::uint64_t cooked_platform_block_offset = 0;
    /** Byte count of the opaque cooked platform block. */
    std::uint64_t cooked_platform_block_size = 0;
    /** Offset where opaque trailing bytes begin. */
    std::uint64_t opaque_tail_offset = 0;
    /** Byte count of opaque trailing bytes. */
    std::uint64_t opaque_tail_size = 0;
    /** Bytes consumed from the input prefix. */
    std::size_t consumed = 0;
};

/** Decodes and classifies the two-byte FStripDataFlags prefix. */
ValueResult<TextureStripFlags> decode_texture_strip_flags(bool swapped,
                                                          std::span<const std::uint8_t> bytes,
                                                          std::size_t& out_consumed);

/** Decodes UTexture FStripDataFlags and reports its opaque tail. */
ValueResult<TextureNativePrefix> decode_texture_native_prefix(bool swapped,
                                                              std::span<const std::uint8_t> bytes);

/** Decodes UTexture2D strip flags, bCooked and the cooked-path branch. */
ValueResult<Texture2DNativePrefix>
decode_texture2d_native_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                               bool exposed_to_cooked_path);

/** Decodes UTexture2D strip flags and bCooked without traversing the cooked branch. */
ValueResult<Texture2DNativePrefix>
decode_texture2d_header_prefix(bool swapped, std::span<const std::uint8_t> bytes);

/** Rejects cooked UTexture2D native branch metadata. */
Status validate_texture2d_uncooked(const Texture2DNativePrefix& prefix);

/** Encodes an uncooked UTexture/UTexture2D native tail with opaque trailing bytes. */
ValueResult<std::vector<std::uint8_t>>
encode_texture_export_native_tail(bool swapped, bool is_texture2d, std::uint8_t global_strip_flags,
                                  std::uint8_t class_strip_flags,
                                  std::span<const std::uint8_t> opaque_tail);

} // namespace libuasset
