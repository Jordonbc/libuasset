// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/compressed_buffer.h>

#include <array>
#include <cstring>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/blake3.h"
#include "format/compressed_buffer.h"
#include <libuasset/advanced/package/trailer.h>

namespace {

using libuasset::CompressedBufferHeader;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "compressed-buffer";
constexpr std::uint8_t GMethodNone = 0U;
constexpr std::uint8_t GMethodOodle = 3U;
constexpr std::uint8_t GMethodLz4 = 4U;

} // namespace

uasset_status uasset_compressed_buffer_decode(const uint8_t* data, size_t size,
                                              uasset_compressed_buffer_info* out,
                                              size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input, output and consumed pointers are required", GSection);
            }
            std::size_t consumed = 0U;
            ValueResult<CompressedBufferHeader> decoded = libuasset::decode_compressed_buffer(
                std::span<const std::uint8_t>(data, size), consumed);
            if (!decoded) {
                const Error converted = decoded.error();
                return set_error(error, converted);
            }
            uasset_compressed_buffer_info result;
            result.struct_size = sizeof(result);
            result.magic = decoded->magic;
            result.crc32 = decoded->crc32;
            result.method = decoded->method;
            result.compressor = decoded->compressor;
            result.compression_level = decoded->compression_level;
            result.block_size_exponent = decoded->block_size_exponent;
            result.block_count = decoded->block_count;
            result.total_raw_size = decoded->total_raw_size;
            result.total_compressed_size = decoded->total_compressed_size;
            for (std::size_t index = 0; index < sizeof(result.raw_hash); ++index) {
                result.raw_hash[index] = decoded->raw_hash[index];
            }
            result.method_known = (decoded->method == GMethodNone ||
                                   decoded->method == GMethodOodle || decoded->method == GMethodLz4)
                                      ? 1U
                                      : 0U;
            result.crc_matches = 1U;
            result.reserved[0] = 0U;
            result.reserved[1] = 0U;
            *out = result;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected compressed buffer decode failure");
}

uasset_status uasset_crc32_mpeg(const uint8_t* data, size_t size, uint32_t initial, uint32_t* out,
                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "CRC input or output pointer is invalid", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            *out = libuasset::compute_crc32_fcompressed(bytes, initial);
            return UASSET_OK;
        },
        GSection, "Unexpected CRC computation failure");
}

uasset_status uasset_package_decode_trailer_compressed_buffer(const uasset_package* package,
                                                              uint32_t entry_index,
                                                              uasset_compressed_buffer_info* out,
                                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (!source.trailer.present || entry_index >= source.trailer.entries.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Trailer entry index is out of range or trailer is absent",
                                    GSection);
            }
            const libuasset::TrailerLookupEntry& entry = source.trailer.entries[entry_index];
            if (!entry.is_local()) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Trailer entry has no local encoded payload", GSection);
            }
            const std::span<const std::uint8_t> payload =
                source.trailer.local_payload_view(source.original_bytes, entry);
            if (payload.empty()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Local trailer payload range is invalid", GSection);
            }
            std::size_t consumed = 0U;
            ValueResult<CompressedBufferHeader> decoded =
                libuasset::decode_compressed_buffer(payload, consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            if (decoded->total_compressed_size != entry.compressed_size ||
                decoded->total_raw_size != entry.raw_size) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Trailer entry sizes disagree with its compressed buffer",
                                    GSection);
            }
            uasset_compressed_buffer_info result;
            result.struct_size = sizeof(result);
            result.magic = decoded->magic;
            result.crc32 = decoded->crc32;
            result.method = decoded->method;
            result.compressor = decoded->compressor;
            result.compression_level = decoded->compression_level;
            result.block_size_exponent = decoded->block_size_exponent;
            result.block_count = decoded->block_count;
            result.total_raw_size = decoded->total_raw_size;
            result.total_compressed_size = decoded->total_compressed_size;
            for (std::size_t index = 0; index < sizeof(result.raw_hash); ++index) {
                result.raw_hash[index] = decoded->raw_hash[index];
            }
            result.method_known = (decoded->method == GMethodNone ||
                                   decoded->method == GMethodOodle || decoded->method == GMethodLz4)
                                      ? 1U
                                      : 0U;
            result.crc_matches = 1U;
            result.reserved[0] = 0U;
            result.reserved[1] = 0U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected trailer compressed buffer failure");
}

uasset_status uasset_compressed_buffer_get_block(const uint8_t* data, size_t size, uint32_t index,
                                                 uint64_t* out_offset, uint64_t* out_size,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_offset == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            std::size_t consumed = 0U;
            ValueResult<libuasset::CompressedBufferBlock> block =
                libuasset::decode_compressed_buffer_block(std::span<const std::uint8_t>(data, size),
                                                          index, consumed);
            if (!block) {
                return set_error(error, block.error());
            }
            *out_offset = block->offset;
            *out_size = block->size;
            return UASSET_OK;
        },
        GSection, "Unexpected compressed buffer block lookup failure");
}

uasset_status uasset_compressed_buffer_encode_none(const uint8_t* raw, size_t raw_size,
                                                   uint8_t compressor, uint8_t compression_level,
                                                   uint8_t block_size_exponent, uint8_t* out,
                                                   size_t out_capacity, size_t* out_consumed,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((raw == nullptr && raw_size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Raw input, output buffer and consumed pointer are required",
                                    GSection);
            }
            const std::span<const std::uint8_t> payload =
                raw == nullptr ? std::span<const std::uint8_t>()
                               : std::span<const std::uint8_t>(raw, raw_size);
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_compressed_buffer_none(payload, compressor, compression_level,
                                                         block_size_exponent);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            if (encoded->size() > out_capacity) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output buffer is too small for encoded compressed buffer",
                                    GSection);
            }
            std::memcpy(out, encoded->data(), encoded->size());
            *out_consumed = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected compressed buffer encode failure");
}

uasset_status uasset_compressed_buffer_verify_raw_hash(const uint8_t* data, size_t size,
                                                       size_t* out_consumed, uint8_t* out_matches,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_matches == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and match output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes(data, size);
            std::size_t consumed = 0U;
            ValueResult<CompressedBufferHeader> decoded =
                libuasset::decode_compressed_buffer(bytes, consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            if (decoded->method != GMethodNone) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Raw hash verification requires the uncompressed None method",
                                    GSection);
            }
            const std::span<const std::uint8_t> raw =
                bytes.subspan(libuasset::kCompressedBufferHeaderBytes,
                              static_cast<std::size_t>(decoded->total_raw_size));
            const std::array<std::uint8_t, 32> digest = libuasset::blake3_32(raw);
            *out_matches = digest == decoded->raw_hash ? 1U : 0U;
            if (out_consumed != nullptr) {
                *out_consumed = consumed;
            }
            return UASSET_OK;
        },
        GSection, "Unexpected compressed buffer raw hash verification failure");
}
