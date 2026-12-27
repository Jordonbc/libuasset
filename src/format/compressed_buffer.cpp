// SPDX-License-Identifier: MPL-2.0

#include "format/compressed_buffer.h"

#include <array>
#include <limits>
#include <vector>

#include "core/blake3.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "compressed-buffer";
constexpr std::size_t GMagicOffset = 0U;
constexpr std::size_t GCrcOffset = 4U;
constexpr std::size_t GMethodOffset = 8U;
constexpr std::size_t GCompressorOffset = 9U;
constexpr std::size_t GLevelOffset = 10U;
constexpr std::size_t GBlockExponentOffset = 11U;
constexpr std::size_t GBlockCountOffset = 12U;
constexpr std::size_t GRawSizeOffset = 16U;
constexpr std::size_t GCompressedSizeOffset = 24U;
constexpr std::size_t GRawHashOffset = 32U;
constexpr std::uint8_t GMethodNone = 0U;
constexpr std::uint8_t GMethodOodle = 3U;
constexpr std::uint8_t GMethodLz4 = 4U;
constexpr std::uint32_t GCrcInitial = 0xFFFFFFFFU;
constexpr std::uint8_t GBlockTableEntryBytes = 4U;

/** Builds a compressed-buffer error with structured path and limit metadata. */
Error compressed_error(ErrorCategory category, std::string message, std::string path,
                       std::string limit, bool has_offset = false, std::size_t offset = 0U) {
    Error error = make_error(category, std::move(message), GSection);
    error.path = std::move(path);
    error.limit = std::move(limit);
    error.offset = static_cast<std::uint64_t>(offset);
    error.has_offset = has_offset;
    return error;
}

/** Reads a big-endian 32-bit integer at a fixed offset. */
std::uint32_t read_be32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    std::uint32_t value = 0U;
    for (std::size_t index = 0; index < 4U; ++index) {
        value = (value << 8U) | bytes[offset + index];
    }
    return value;
}

/** Reads a big-endian 64-bit integer at a fixed offset. */
std::uint64_t read_be64(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    std::uint64_t value = 0U;
    for (std::size_t index = 0; index < 8U; ++index) {
        value = (value << 8U) | bytes[offset + index];
    }
    return value;
}

/** True when method is one recognized by the specification. */
bool known_method(std::uint8_t method) noexcept {
    return method == GMethodNone || method == GMethodOodle || method == GMethodLz4;
}

/** Validates the method-specific block-size table and block byte accounting. */
Status validate_block_table(std::span<const std::uint8_t> bytes, std::uint8_t method,
                            std::uint32_t block_count, std::uint64_t compressed_size) {
    const std::uint64_t payload_bytes = compressed_size - kCompressedBufferHeaderBytes;
    if (method == GMethodNone) {
        return {};
    }
    if (block_count > std::numeric_limits<std::uint32_t>::max() ||
        static_cast<std::uint64_t>(block_count) > payload_bytes / GBlockTableEntryBytes) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Compressed block table exceeds buffer size",
            "CompressedBuffer.BlockTable", "count*4<=payload-bytes", true,
            kCompressedBufferHeaderBytes));
    }
    const std::uint64_t table_bytes =
        static_cast<std::uint64_t>(block_count) * GBlockTableEntryBytes;
    if (table_bytes > payload_bytes) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Compressed block table exceeds payload region",
            "CompressedBuffer.BlockTable", "table-bytes<=payload-bytes", true,
            kCompressedBufferHeaderBytes));
    }
    std::uint64_t block_sum = 0U;
    for (std::uint64_t index = 0; index < block_count; ++index) {
        const std::size_t offset =
            static_cast<std::size_t>(kCompressedBufferHeaderBytes + index * GBlockTableEntryBytes);
        const std::uint32_t block_size = read_be32(bytes, offset);
        if (block_size > payload_bytes - table_bytes - block_sum) {
            return std::unexpected(compressed_error(
                ErrorCategory::malformed_structure, "Compressed block sizes exceed payload region",
                "CompressedBuffer.BlockTable", "sum(block-sizes)==payload-bytes", true, offset));
        }
        block_sum += block_size;
    }
    if (block_sum != payload_bytes - table_bytes) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Compressed block sizes do not cover payload data",
            "CompressedBuffer.BlockTable", "sum(block-sizes)==payload-bytes", true,
            kCompressedBufferHeaderBytes));
    }
    return {};
}

/** Appends a big-endian 32-bit value to a byte vector. */
void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 24U));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

/** Appends a big-endian 64-bit value to a byte vector. */
void append_be64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 56U;; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        if (shift == 0U) {
            break;
        }
    }
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
encode_compressed_buffer_none(std::span<const std::uint8_t> raw, std::uint8_t compressor,
                              std::uint8_t compression_level, std::uint8_t block_size_exponent) {
    const std::uint64_t raw_size = static_cast<std::uint64_t>(raw.size());
    if (raw_size > kCompressedBufferMaxBytes - kCompressedBufferHeaderBytes) {
        return std::unexpected(
            compressed_error(ErrorCategory::unsupported_operation,
                             "Uncompressed FCompressedBuffer total size exceeds the format bound",
                             "CompressedBuffer.TotalCompressedSize", "<=2^48", false));
    }
    const std::uint64_t total = raw_size + kCompressedBufferHeaderBytes;
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(total));
    append_be32(out, kCompressedBufferMagic);
    out.resize(out.size() + 4U, 0U);
    out.push_back(GMethodNone);
    out.push_back(compressor);
    out.push_back(compression_level);
    out.push_back(block_size_exponent);
    append_be32(out, 0U);
    append_be64(out, raw_size);
    append_be64(out, total);
    const std::array<std::uint8_t, 32> hash = blake3_32(raw);
    out.insert(out.end(), hash.begin(), hash.end());
    const std::span<const std::uint8_t> covered(out.data() + GMethodOffset,
                                                kCompressedBufferHeaderBytes - GMethodOffset);
    const std::uint32_t crc = compute_crc32_fcompressed(covered, GCrcInitial);
    out[GCrcOffset] = static_cast<std::uint8_t>(crc >> 24U);
    out[GCrcOffset + 1U] = static_cast<std::uint8_t>((crc >> 16U) & 0xFFU);
    out[GCrcOffset + 2U] = static_cast<std::uint8_t>((crc >> 8U) & 0xFFU);
    out[GCrcOffset + 3U] = static_cast<std::uint8_t>(crc & 0xFFU);
    out.insert(out.end(), raw.begin(), raw.end());
    return out;
}

std::uint32_t compute_crc32_fcompressed(std::span<const std::uint8_t> data,
                                        std::uint32_t initial) noexcept {
    constexpr std::uint32_t GPolynomial = 0x04C11DB7U;
    constexpr std::uint32_t GTopBit = 0x80000000U;
    std::uint32_t crc = initial;
    for (const std::uint8_t byte : data) {
        crc ^= static_cast<std::uint32_t>(byte) << 24U;
        for (std::size_t bit = 0; bit < 8U; ++bit) {
            crc = (crc & GTopBit) != 0U ? (crc << 1U) ^ GPolynomial : (crc << 1U);
        }
    }
    return crc;
}

ValueResult<CompressedBufferHeader> decode_compressed_buffer(std::span<const std::uint8_t> bytes,
                                                             std::size_t& out_consumed) {
    if (bytes.size() < kCompressedBufferHeaderBytes) {
        return std::unexpected(
            compressed_error(ErrorCategory::malformed_structure,
                             "Compressed buffer is shorter than its 64-byte header",
                             "CompressedBuffer.Header", "minimum=64", true, 0U));
    }
    CompressedBufferHeader header;
    header.magic = read_be32(bytes, GMagicOffset);
    if (header.magic != kCompressedBufferMagic) {
        return std::unexpected(
            compressed_error(ErrorCategory::malformed_structure,
                             "Compressed buffer magic is invalid; expected 0xB7756362",
                             "CompressedBuffer.Magic", "0xB7756362", true, GMagicOffset));
    }
    header.crc32 = read_be32(bytes, GCrcOffset);
    header.method = bytes[GMethodOffset];
    header.compressor = bytes[GCompressorOffset];
    header.compression_level = bytes[GLevelOffset];
    header.block_size_exponent = bytes[GBlockExponentOffset];
    header.block_count = read_be32(bytes, GBlockCountOffset);
    header.total_raw_size = read_be64(bytes, GRawSizeOffset);
    header.total_compressed_size = read_be64(bytes, GCompressedSizeOffset);
    for (std::size_t index = 0; index < header.raw_hash.size(); ++index) {
        header.raw_hash[index] = bytes[GRawHashOffset + index];
    }
    if (!known_method(header.method)) {
        return std::unexpected(compressed_error(
            ErrorCategory::unsupported_compression,
            "Compressed buffer method " + std::to_string(header.method) + " is unsupported",
            "CompressedBuffer.Method", "NONE=0|OODLE=3|LZ4=4", true, GMethodOffset));
    }
    if (header.total_compressed_size < kCompressedBufferHeaderBytes ||
        header.total_compressed_size > kCompressedBufferMaxBytes ||
        header.total_compressed_size > bytes.size()) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure,
            "Compressed buffer TotalCompressedSize " +
                std::to_string(header.total_compressed_size) + " is outside the input bounds",
            "CompressedBuffer.TotalCompressedSize", "minimum=64|maximum=2^48|<=input-size", true,
            GCompressedSizeOffset));
    }
    if (header.method == GMethodNone &&
        header.total_compressed_size != header.total_raw_size + kCompressedBufferHeaderBytes) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure,
            "Uncompressed FCompressedBuffer sizes do not satisfy raw + header = compressed",
            "CompressedBuffer.TotalCompressedSize", "TotalRawSize+64", true,
            GCompressedSizeOffset));
    }
    const Status table = validate_block_table(bytes, header.method, header.block_count,
                                              header.total_compressed_size);
    if (!table) {
        return std::unexpected(table.error());
    }
    const std::uint64_t metadata_bytes =
        header.method == GMethodNone
            ? 0U
            : static_cast<std::uint64_t>(header.block_count) * GBlockTableEntryBytes;
    if (metadata_bytes > bytes.size() - kCompressedBufferHeaderBytes) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure,
            "Compressed method metadata exceeds the buffer bounds", "CompressedBuffer.BlockTable",
            "metadata<=buffer-bytes", true, kCompressedBufferHeaderBytes));
    }
    const std::size_t crc_covered_size =
        (kCompressedBufferHeaderBytes - GMethodOffset) + static_cast<std::size_t>(metadata_bytes);
    const std::span<const std::uint8_t> covered = bytes.subspan(GMethodOffset, crc_covered_size);
    const std::uint32_t computed = compute_crc32_fcompressed(covered, GCrcInitial);
    if (computed != header.crc32) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Compressed buffer CRC-32 does not match header",
            "CompressedBuffer.Crc32", "crc32==computed", true, GCrcOffset));
    }
    out_consumed = static_cast<std::size_t>(header.total_compressed_size);
    return header;
}

ValueResult<CompressedBufferBlock>
decode_compressed_buffer_block(std::span<const std::uint8_t> bytes, std::uint32_t index,
                               std::size_t& out_consumed) {
    std::size_t consumed = 0U;
    ValueResult<CompressedBufferHeader> header = decode_compressed_buffer(bytes, consumed);
    if (!header) {
        return std::unexpected(header.error());
    }
    CompressedBufferBlock block;
    if (header->method == GMethodNone) {
        if (index != 0U) {
            return std::unexpected(compressed_error(ErrorCategory::invalid_argument,
                                                    "Uncompressed buffer has one implicit block",
                                                    "CompressedBuffer.BlockIndex", "index=0"));
        }
        block.offset = kCompressedBufferHeaderBytes;
        block.size = header->total_raw_size;
        out_consumed = consumed;
        return block;
    }
    if (index >= header->block_count) {
        return std::unexpected(compressed_error(ErrorCategory::invalid_argument,
                                                "Compressed block index is out of range",
                                                "CompressedBuffer.BlockIndex", "index<BlockCount"));
    }
    const std::uint64_t table_bytes =
        static_cast<std::uint64_t>(header->block_count) * GBlockTableEntryBytes;
    std::uint64_t offset = kCompressedBufferHeaderBytes + table_bytes;
    for (std::uint32_t current = 0U; current < index; ++current) {
        const std::size_t entry_offset = static_cast<std::size_t>(kCompressedBufferHeaderBytes +
                                                                  current * GBlockTableEntryBytes);
        offset += read_be32(bytes, entry_offset);
    }
    const std::size_t entry_offset =
        static_cast<std::size_t>(kCompressedBufferHeaderBytes + index * GBlockTableEntryBytes);
    block.offset = offset;
    block.size = read_be32(bytes, entry_offset);
    out_consumed = consumed;
    return block;
}

} // namespace libuasset
