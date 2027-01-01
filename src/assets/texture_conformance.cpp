// SPDX-License-Identifier: MPL-2.0

#include "assets/texture_conformance.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

namespace libuasset {
namespace {

constexpr std::size_t GPlaceholderBytes = 15U;
constexpr std::size_t GHashBytes = 20U;

std::unexpected<Error> malformed(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::malformed_structure, message, section));
}

std::unexpected<Error> invalid(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::invalid_argument, message, section));
}

ValueResult<bool> read_bool32(BinaryReader& reader, const char* message, const char* section) {
    bool value = false;
    if (!reader.read_bool32(value)) {
        return malformed(message, section);
    }
    return value;
}

Status write_pixel_format(BinaryWriter& writer, const std::string& format, const char* section) {
    ValueResult<FString> string = FString::from_utf8(format);
    if (!string) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Texture PixelFormat is not valid UTF-8", section));
    }
    return writer.write_fstring(*string);
}

ValueResult<std::string> read_pixel_format(BinaryReader& reader, const ParseLimits& limits,
                                           const char* section) {
    ValueResult<FString> string = reader.read_fstring(limits);
    if (!string) {
        return malformed("Texture PixelFormat FString is truncated", section);
    }
    return string->to_utf8();
}

} // namespace

ValueResult<VirtualTextureChunkMetadataList>
decode_virtual_texture_chunk_metadata(bool swapped, std::span<const std::uint8_t> bytes,
                                      bool cooked, std::uint32_t layer_count,
                                      const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count) || count < 0 ||
        static_cast<std::size_t>(count) > effective_max_entries(limits)) {
        return malformed("Virtual texture chunk count is invalid", section);
    }
    VirtualTextureChunkMetadataList result;
    result.num_chunks = count;
    result.chunks.reserve(static_cast<std::size_t>(count));
    for (std::int32_t ordinal = 0; ordinal < count; ++ordinal) {
        VirtualTextureChunkMetadata chunk;
        const std::span<std::uint8_t> hash_span(chunk.bulk_data_hash);
        if (!reader.read_into(hash_span) || !reader.read_u32(chunk.size_in_bytes) ||
            !reader.read_u32(chunk.codec_payload_size)) {
            return malformed("Virtual texture chunk metadata is truncated", section);
        }
        chunk.layer_codecs.reserve(layer_count);
        chunk.layer_codec_payload_offsets.reserve(layer_count);
        for (std::uint32_t layer = 0U; layer < layer_count; ++layer) {
            std::uint8_t codec = 0U;
            std::uint32_t offset = 0U;
            if (!reader.read_u8(codec) || !reader.read_u32(offset)) {
                return malformed("Virtual texture layer codec metadata is truncated", section);
            }
            chunk.layer_codecs.push_back(codec);
            chunk.layer_codec_payload_offsets.push_back(offset);
        }
        const std::span<const std::uint8_t> remaining =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        const ValueResult<std::size_t> consumed =
            decode_bulk_record(remaining, swapped, chunk.bulk);
        if (!consumed) {
            return std::unexpected(consumed.error());
        }
        if (!reader.skip(*consumed)) {
            return malformed("Virtual texture chunk bulk record is truncated", section);
        }
        if ((chunk.bulk.flags & bulk_flags::kForceInlinePayload) != 0U &&
            chunk.bulk.size_on_disk > 0) {
            if (static_cast<std::uint64_t>(chunk.bulk.size_on_disk) > reader.remaining()) {
                return malformed("Virtual texture chunk inline payload is truncated", section);
            }
            chunk.has_inline_payload = true;
            chunk.inline_payload_offset = reader.position();
            chunk.inline_payload_size = static_cast<std::uint64_t>(chunk.bulk.size_on_disk);
            if (!reader.skip(chunk.inline_payload_size)) {
                return malformed("Virtual texture chunk inline payload is truncated", section);
            }
        }
        if (!cooked) {
            ValueResult<std::string> key = read_pixel_format(reader, limits, section);
            if (!key) {
                return std::unexpected(key.error());
            }
            chunk.has_derived_data_key = true;
            chunk.derived_data_key = *key;
        }
        result.chunks.push_back(std::move(chunk));
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_virtual_texture_chunk_metadata(bool swapped, const VirtualTextureChunkMetadataList& list,
                                      bool cooked, const ParseLimits& limits, const char* section) {
    if (static_cast<std::size_t>(list.num_chunks) > effective_max_entries(limits)) {
        return invalid("Virtual texture chunk count exceeds configured limits", section);
    }
    if (static_cast<std::size_t>(list.num_chunks) != list.chunks.size()) {
        return invalid("Virtual texture chunk count disagrees with chunk list", section);
    }
    BinaryWriter writer(swapped);
    writer.write_i32(list.num_chunks);
    for (const VirtualTextureChunkMetadata& chunk : list.chunks) {
        if (chunk.layer_codecs.size() != chunk.layer_codec_payload_offsets.size()) {
            return invalid("Virtual texture layer codec metadata sizes disagree", section);
        }
        writer.write_bytes(chunk.bulk_data_hash);
        writer.write_u32(chunk.size_in_bytes);
        writer.write_u32(chunk.codec_payload_size);
        for (std::size_t layer = 0U; layer < chunk.layer_codecs.size(); ++layer) {
            writer.write_u8(chunk.layer_codecs[layer]);
            writer.write_u32(chunk.layer_codec_payload_offsets[layer]);
        }
        ValueResult<std::vector<std::uint8_t>> encoded = encode_bulk_record(chunk.bulk, swapped);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
        if (!cooked) {
            const Status key = write_pixel_format(writer, chunk.derived_data_key, section);
            if (!key) {
                return std::unexpected(key.error());
            }
        }
    }
    return writer.take_bytes();
}

ValueResult<TexturePlatformData>
decode_texture_platform_data(bool swapped, std::span<const std::uint8_t> bytes,
                             const TexturePlatformDecodeOptions& options, const char* section) {
    BinaryReader reader(bytes, swapped);
    TexturePlatformData result;
    result.cooked = options.cooked;
    result.is_virtual = false;
    if (options.cooked) {
        bool derived = false;
        if (!reader.read_bool8(derived)) {
            return malformed("Texture platform bUsingDerivedData bool is invalid", section);
        }
        result.using_derived_data = derived;
    }
    if (result.using_derived_data) {
        result.derived_branch = true;
        if (!reader.read_i32(result.mip_size_x) || !reader.read_i32(result.mip_size_y) ||
            !reader.read_i32(result.mip_size_z)) {
            return malformed("Texture derived-data MipSize fields are truncated", section);
        }
        ValueResult<bool> is_virtual =
            read_bool32(reader, "Texture derived-data bIsVirtual bool is invalid", section);
        if (!is_virtual) {
            return std::unexpected(is_virtual.error());
        }
        result.is_virtual_derived = *is_virtual;
        if (*is_virtual) {
            result.has_derived_tail = true;
            result.derived_tail_offset = reader.position();
            result.consumed = static_cast<std::size_t>(reader.position());
            result.opaque_tail_offset = result.derived_tail_offset;
            result.opaque_tail_size = bytes.size() - result.opaque_tail_offset;
            return result;
        }
        if (!reader.read_i32(result.derived_mip_size_x) ||
            !reader.read_i32(result.derived_mip_size_y) ||
            !reader.read_i32(result.derived_mip_size_z) || !reader.read_u32(result.packed_data)) {
            return malformed("Texture derived-data bulk header is truncated", section);
        }
        if (options.serialize_mip_data && options.has_opt_data) {
            if (!reader.read_u32(result.opt_data.ext_data) ||
                !reader.read_u32(result.opt_data.num_mips_in_tail)) {
                return malformed("Texture OptData is truncated", section);
            }
            result.has_opt_data = true;
        }
        ValueResult<std::string> format = read_pixel_format(reader, options.limits, section);
        if (!format) {
            return std::unexpected(format.error());
        }
        result.pixel_format = std::move(*format);
        if (!reader.read_i32(result.num_mips) || !reader.read_i32(result.first_mip_to_serialize) ||
            result.num_mips < 0) {
            return malformed("Texture derived-data mip header is invalid", section);
        }
        result.has_first_mip_to_serialize = true;
        result.has_derived_tail = true;
        result.derived_tail_offset = reader.position();
        result.consumed = static_cast<std::size_t>(reader.position());
        result.opaque_tail_offset = result.derived_tail_offset;
        result.opaque_tail_size = bytes.size() - result.opaque_tail_offset;
        return result;
    }

    if (options.cooked) {
        if (reader.remaining() < GPlaceholderBytes) {
            return malformed("Texture cooked 15-byte placeholder is truncated", section);
        }
        const std::span<const std::uint8_t> placeholder =
            bytes.subspan(static_cast<std::size_t>(reader.position()), GPlaceholderBytes);
        for (const std::uint8_t byte : placeholder) {
            if (byte != 0U) {
                return malformed("Texture cooked 15-byte placeholder is not zero", section);
            }
        }
        if (!reader.skip(GPlaceholderBytes)) {
            return malformed("Texture cooked 15-byte placeholder is truncated", section);
        }
    }
    if (!reader.read_i32(result.size_x) || !reader.read_i32(result.size_y) ||
        !reader.read_u32(result.packed_data)) {
        return malformed("Texture platform SizeX/SizeY/PackedData is truncated", section);
    }
    ValueResult<std::string> format = read_pixel_format(reader, options.limits, section);
    if (!format) {
        return std::unexpected(format.error());
    }
    result.pixel_format = std::move(*format);
    if (options.serialize_mip_data && options.has_opt_data) {
        if (!reader.read_u32(result.opt_data.ext_data) ||
            !reader.read_u32(result.opt_data.num_mips_in_tail)) {
            return malformed("Texture OptData is truncated", section);
        }
        result.has_opt_data = true;
    }
    if (options.has_cpu_copy) {
        if (!reader.read_i32(result.cpu_copy.size_x) || !reader.read_i32(result.cpu_copy.size_y) ||
            !reader.read_i32(result.cpu_copy.num_slices) ||
            !reader.read_u8(result.cpu_copy.format)) {
            return malformed("Texture CPU-copy header is truncated", section);
        }
        ValueResult<bool> gamma =
            read_bool32(reader, "Texture CPU-copy GammaSpace bool is invalid", section);
        if (!gamma) {
            return std::unexpected(gamma.error());
        }
        result.cpu_copy.gamma_space = *gamma;
        std::int32_t raw_size = 0;
        if (!reader.read_i32(raw_size) || raw_size < 0 ||
            static_cast<std::size_t>(raw_size) > effective_max_entries(options.limits) ||
            static_cast<std::uint64_t>(raw_size) > reader.remaining()) {
            return malformed("Texture CPU-copy RawData is invalid", section);
        }
        result.cpu_copy.raw_data.resize(static_cast<std::size_t>(raw_size));
        const std::span<std::uint8_t> raw_span(result.cpu_copy.raw_data);
        if (raw_size != 0 && !reader.read_into(raw_span)) {
            return malformed("Texture CPU-copy RawData is truncated", section);
        }
        result.has_cpu_copy = true;
    }
    if (options.cooked) {
        if (!reader.read_i32(result.first_mip_to_serialize)) {
            return malformed("Texture FirstMipToSerialize is truncated", section);
        }
        result.has_first_mip_to_serialize = true;
    }
    if (!reader.read_i32(result.num_mips) || result.num_mips < 0 ||
        static_cast<std::size_t>(result.num_mips) > effective_max_entries(options.limits)) {
        return malformed("Texture NumMips is invalid", section);
    }
    result.mips.reserve(static_cast<std::size_t>(result.num_mips));
    for (std::int32_t ordinal = 0; ordinal < result.num_mips; ++ordinal) {
        Texture2DMipMap mip;
        if (options.serialize_mip_data) {
            const std::span<const std::uint8_t> remaining =
                bytes.subspan(static_cast<std::size_t>(reader.position()));
            const ValueResult<std::size_t> consumed =
                decode_bulk_record(remaining, swapped, mip.bulk);
            if (!consumed) {
                return std::unexpected(consumed.error());
            }
            mip.has_bulk = true;
            if (!reader.skip(*consumed)) {
                return malformed("Texture mip bulk record is truncated", section);
            }
            if ((mip.bulk.flags & bulk_flags::kForceInlinePayload) != 0U &&
                mip.bulk.size_on_disk > 0) {
                if (static_cast<std::uint64_t>(mip.bulk.size_on_disk) > reader.remaining()) {
                    return malformed("Texture mip inline payload is truncated", section);
                }
                mip.has_inline_payload = true;
                mip.inline_payload_offset = reader.position();
                mip.inline_payload_size = static_cast<std::uint64_t>(mip.bulk.size_on_disk);
                if (!reader.skip(mip.inline_payload_size)) {
                    return malformed("Texture mip inline payload is truncated", section);
                }
            }
        }
        if (!reader.read_i32(mip.size_x) || !reader.read_i32(mip.size_y) ||
            !reader.read_i32(mip.size_z)) {
            return malformed("Texture mip SizeX/Y/Z is truncated", section);
        }
        if (options.editor_non_filtered) {
            if (!reader.read_u8(mip.file_region_type)) {
                return malformed("Texture mip FileRegionType is truncated", section);
            }
            ValueResult<bool> paged =
                read_bool32(reader, "Texture mip bPagedToDerivedData is invalid", section);
            if (!paged) {
                return std::unexpected(paged.error());
            }
            mip.has_editor_region = true;
            mip.paged_to_derived_data = *paged;
        }
        result.mips.push_back(std::move(mip));
    }
    ValueResult<bool> is_virtual =
        read_bool32(reader, "Texture bIsVirtual bool is invalid", section);
    if (!is_virtual) {
        return std::unexpected(is_virtual.error());
    }
    result.is_virtual = *is_virtual;
    if (*is_virtual && options.has_virtual_built_data) {
        result.has_virtual_chunks = true;
        // VirtualTextureBuiltData outer arrays precede chunk metadata; keep them opaque.
        result.opaque_tail_offset = reader.position();
        result.opaque_tail_size = reader.remaining();
        result.consumed = static_cast<std::size_t>(reader.position());
        return result;
    }
    result.opaque_tail_offset = reader.position();
    result.opaque_tail_size = reader.remaining();
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_texture_platform_data(bool swapped, const TexturePlatformData& data,
                             const TexturePlatformDecodeOptions& options, const char* section) {
    BinaryWriter writer(swapped);
    if (options.cooked) {
        writer.write_bool8(data.using_derived_data);
    }
    if (data.derived_branch || data.using_derived_data) {
        if (data.has_derived_tail) {
            return invalid("Texture derived-data mip reference tail is opaque; cannot encode",
                           section);
        }
        writer.write_i32(data.mip_size_x);
        writer.write_i32(data.mip_size_y);
        writer.write_i32(data.mip_size_z);
        writer.write_bool32(data.is_virtual_derived);
        if (data.is_virtual_derived) {
            return writer.take_bytes();
        }
        writer.write_i32(data.derived_mip_size_x);
        writer.write_i32(data.derived_mip_size_y);
        writer.write_i32(data.derived_mip_size_z);
        writer.write_u32(data.packed_data);
        if (options.serialize_mip_data && options.has_opt_data) {
            writer.write_u32(data.opt_data.ext_data);
            writer.write_u32(data.opt_data.num_mips_in_tail);
        }
        const Status format = write_pixel_format(writer, data.pixel_format, section);
        if (!format) {
            return std::unexpected(format.error());
        }
        writer.write_i32(data.num_mips);
        writer.write_i32(data.first_mip_to_serialize);
        return writer.take_bytes();
    }
    if (options.cooked) {
        const std::array<std::uint8_t, GPlaceholderBytes> zeros{};
        writer.write_bytes(zeros);
    }
    writer.write_i32(data.size_x);
    writer.write_i32(data.size_y);
    writer.write_u32(data.packed_data);
    const Status format = write_pixel_format(writer, data.pixel_format, section);
    if (!format) {
        return std::unexpected(format.error());
    }
    if (options.serialize_mip_data && options.has_opt_data) {
        writer.write_u32(data.opt_data.ext_data);
        writer.write_u32(data.opt_data.num_mips_in_tail);
    }
    if (options.has_cpu_copy) {
        writer.write_i32(data.cpu_copy.size_x);
        writer.write_i32(data.cpu_copy.size_y);
        writer.write_i32(data.cpu_copy.num_slices);
        writer.write_u8(data.cpu_copy.format);
        writer.write_bool32(data.cpu_copy.gamma_space);
        writer.write_i32(static_cast<std::int32_t>(data.cpu_copy.raw_data.size()));
        writer.write_bytes(data.cpu_copy.raw_data);
    }
    if (options.cooked) {
        writer.write_i32(data.first_mip_to_serialize);
    }
    if (data.mips.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return invalid("Texture mip count exceeds int32 range", section);
    }
    writer.write_i32(static_cast<std::int32_t>(data.mips.size()));
    for (const Texture2DMipMap& mip : data.mips) {
        if (options.serialize_mip_data) {
            ValueResult<std::vector<std::uint8_t>> encoded = encode_bulk_record(mip.bulk, swapped);
            if (!encoded) {
                return std::unexpected(encoded.error());
            }
            writer.write_bytes(*encoded);
        }
        writer.write_i32(mip.size_x);
        writer.write_i32(mip.size_y);
        writer.write_i32(mip.size_z);
        if (options.editor_non_filtered) {
            writer.write_u8(mip.file_region_type);
            writer.write_bool32(mip.paged_to_derived_data);
        }
    }
    writer.write_bool32(data.is_virtual);
    if (data.is_virtual && options.has_virtual_built_data) {
        if (data.virtual_chunks.num_chunks != 0 || !data.virtual_chunks.chunks.empty()) {
            return invalid("VirtualTextureBuiltData outer framing is opaque; cannot encode",
                           section);
        }
    }
    return writer.take_bytes();
}

ValueResult<Texture2DPlatformPrefix>
decode_texture2d_platform_branch(bool swapped, std::span<const std::uint8_t> bytes, bool cooked,
                                 bool serialize_mip_data,
                                 const TexturePlatformDecodeOptions& options, const char* section) {
    TexturePlatformDecodeOptions local = options;
    local.cooked = cooked;
    local.serialize_mip_data = serialize_mip_data;
    ValueResult<TexturePlatformData> decoded =
        decode_texture_platform_data(swapped, bytes, local, section);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    Texture2DPlatformPrefix result;
    result.cooked = cooked;
    result.serialize_mip_data = serialize_mip_data;
    result.has_cooked_placeholder =
        cooked && !decoded->using_derived_data && !decoded->derived_branch;
    result.platform = std::move(*decoded);
    result.consumed = result.platform.consumed;
    return result;
}

} // namespace libuasset
