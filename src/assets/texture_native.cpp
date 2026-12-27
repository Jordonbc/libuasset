// SPDX-License-Identifier: MPL-2.0

#include "assets/texture_native.h"

#include <limits>

#include "format/binary_io.h"

namespace {

constexpr const char* GSection = "texture-readers";
constexpr const char* GWriteSection = "texture-export-write";
constexpr std::size_t GStripFlagsBytes = 2U;
constexpr std::size_t GBool32Bytes = 4U;
constexpr std::uint8_t GDocumentedGlobalMask = 0x07U;
constexpr std::uint8_t GEditorOnlyBit = 0x01U;
constexpr std::uint8_t GAudioVisualBit = 0x02U;
constexpr std::uint8_t GNeededForCookingBit = 0x04U;

/** Fills classified GlobalStripFlags fields from the stored raw byte. */
libuasset::TextureStripFlags classify_strip_flags(std::uint8_t global_flags,
                                                  std::uint8_t class_flags) noexcept {
    libuasset::TextureStripFlags flags;
    flags.global_flags = global_flags;
    flags.class_flags = class_flags;
    flags.editor_only = (global_flags & GEditorOnlyBit) != 0U ? 1U : 0U;
    flags.audio_visual = (global_flags & GAudioVisualBit) != 0U ? 1U : 0U;
    flags.needed_for_cooking = (global_flags & GNeededForCookingBit) != 0U ? 1U : 0U;
    flags.unknown_global = static_cast<std::uint8_t>(global_flags & ~GDocumentedGlobalMask);
    flags.has_unknown_global = flags.unknown_global != 0U ? 1U : 0U;
    return flags;
}

/** Computes the remaining byte count after a prefix offset. */
std::uint64_t remaining_size(std::uint64_t total, std::uint64_t offset) noexcept {
    return total > offset ? total - offset : 0U;
}

/** Reads one validated generic bool32 from a bounded suffix. */
libuasset::ValueResult<bool> read_bool32(bool swapped, std::span<const std::uint8_t> bytes,
                                         const char* message) {
    libuasset::BinaryReader reader(bytes, swapped);
    bool value = false;
    if (!reader.read_bool32(value)) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                                     message, GSection));
    }
    return value;
}

} // namespace

libuasset::ValueResult<libuasset::TextureStripFlags>
libuasset::decode_texture_strip_flags(bool swapped, std::span<const std::uint8_t> bytes,
                                      std::size_t& out_consumed) {
    BinaryReader reader(bytes, swapped);
    std::uint8_t global_flags = 0U;
    std::uint8_t class_flags = 0U;
    Status status = reader.read_u8(global_flags);
    status = status ? reader.read_u8(class_flags) : status;
    if (!status) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Texture strip flags are truncated", GSection));
    }
    out_consumed = GStripFlagsBytes;
    return classify_strip_flags(global_flags, class_flags);
}

libuasset::ValueResult<libuasset::TextureNativePrefix>
libuasset::decode_texture_native_prefix(bool swapped, std::span<const std::uint8_t> bytes) {
    TextureNativePrefix result;
    std::size_t consumed = 0U;
    ValueResult<TextureStripFlags> strip = decode_texture_strip_flags(swapped, bytes, consumed);
    if (!strip) {
        return std::unexpected(strip.error());
    }
    result.strip = *strip;
    result.consumed = consumed;
    result.opaque_tail_offset = static_cast<std::uint64_t>(consumed);
    result.opaque_tail_size =
        remaining_size(static_cast<std::uint64_t>(bytes.size()), result.opaque_tail_offset);
    return result;
}

libuasset::ValueResult<libuasset::Texture2DNativePrefix>
libuasset::decode_texture2d_native_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                                          bool exposed_to_cooked_path) {
    Texture2DNativePrefix result;
    std::size_t consumed = 0U;
    ValueResult<TextureStripFlags> strip = decode_texture_strip_flags(swapped, bytes, consumed);
    if (!strip) {
        return std::unexpected(strip.error());
    }
    result.strip = *strip;
    const std::span<const std::uint8_t> after_strip = bytes.subspan(consumed);
    const ValueResult<bool> cooked =
        read_bool32(swapped, after_strip, "Texture2D bCooked bool is truncated or invalid");
    if (!cooked) {
        return std::unexpected(cooked.error());
    }
    result.b_cooked = *cooked ? 1U : 0U;
    if (*cooked || exposed_to_cooked_path) {
        const std::span<const std::uint8_t> after_cooked = after_strip.subspan(GBool32Bytes);
        const ValueResult<bool> serialize_mip = read_bool32(
            swapped, after_cooked, "Texture2D bSerializeMipData bool is truncated or invalid");
        if (!serialize_mip) {
            return std::unexpected(serialize_mip.error());
        }
        result.has_cooked_branch = 1U;
        result.has_serialize_mip_data = 1U;
        result.serialize_mip_data = *serialize_mip ? 1U : 0U;
        result.consumed = consumed + GBool32Bytes + GBool32Bytes;
        result.cooked_platform_block_offset = static_cast<std::uint64_t>(result.consumed);
        result.cooked_platform_block_size = remaining_size(static_cast<std::uint64_t>(bytes.size()),
                                                           result.cooked_platform_block_offset);
        result.opaque_tail_offset = result.cooked_platform_block_offset;
        result.opaque_tail_size = result.cooked_platform_block_size;
        return result;
    }
    result.consumed = consumed + GBool32Bytes;
    result.opaque_tail_offset = static_cast<std::uint64_t>(result.consumed);
    result.opaque_tail_size =
        remaining_size(static_cast<std::uint64_t>(bytes.size()), result.opaque_tail_offset);
    return result;
}

libuasset::ValueResult<libuasset::Texture2DNativePrefix>
libuasset::decode_texture2d_header_prefix(bool swapped, std::span<const std::uint8_t> bytes) {
    Texture2DNativePrefix result;
    std::size_t consumed = 0U;
    ValueResult<TextureStripFlags> strip = decode_texture_strip_flags(swapped, bytes, consumed);
    if (!strip) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Texture2D strip flags are truncated", GSection));
    }
    const std::span<const std::uint8_t> after_strip = bytes.subspan(consumed);
    const ValueResult<bool> cooked =
        read_bool32(swapped, after_strip, "Texture2D bCooked bool is truncated or invalid");
    if (!cooked) {
        return std::unexpected(cooked.error());
    }
    result.strip = *strip;
    result.b_cooked = *cooked ? 1U : 0U;
    result.consumed = consumed + GBool32Bytes;
    result.cooked_platform_block_offset = static_cast<std::uint64_t>(result.consumed);
    result.cooked_platform_block_size = remaining_size(static_cast<std::uint64_t>(bytes.size()),
                                                       result.cooked_platform_block_offset);
    return result;
}

libuasset::Status libuasset::validate_texture2d_uncooked(const Texture2DNativePrefix& prefix) {
    if (prefix.b_cooked != 0U || prefix.has_cooked_branch != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_cooked,
                       "Cooked UTexture2D platform data is outside uncooked scope", GSection));
    }
    return {};
}

libuasset::ValueResult<std::vector<std::uint8_t>> libuasset::encode_texture_export_native_tail(
    bool swapped, bool is_texture2d, std::uint8_t global_strip_flags,
    std::uint8_t class_strip_flags, std::span<const std::uint8_t> opaque_tail) {
    const std::size_t prefix_bytes = GStripFlagsBytes + (is_texture2d ? GBool32Bytes : 0U);
    if (opaque_tail.size() > std::numeric_limits<std::size_t>::max() - prefix_bytes) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Texture opaque tail exceeds supported bounds",
                                          GWriteSection));
    }
    BinaryWriter writer(swapped);
    writer.write_u8(global_strip_flags);
    writer.write_u8(class_strip_flags);
    if (is_texture2d) {
        writer.write_bool32(false);
    }
    if (!opaque_tail.empty()) {
        writer.write_bytes(opaque_tail);
    }
    return writer.take_bytes();
}
