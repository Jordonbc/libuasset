// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"

namespace libuasset {

/** Decoded FCompressedBuffer header after structural and CRC validation. */
struct CompressedBufferHeader {
    /** Stored header magic (validated as kCompressedBufferMagic). */
    std::uint32_t magic = 0;
    /** Stored big-endian CRC-32. */
    std::uint32_t crc32 = 0;
    /** Compression method byte (0 None, 3 Oodle, 4 LZ4). */
    std::uint8_t method = 0;
    /** Method-specific compressor selector. */
    std::uint8_t compressor = 0;
    /** Compression level byte. */
    std::uint8_t compression_level = 0;
    /** Block size exponent byte. */
    std::uint8_t block_size_exponent = 0;
    /** Number of stored blocks. */
    std::uint32_t block_count = 0;
    /** Uncompressed payload byte count. */
    std::uint64_t total_raw_size = 0;
    /** Whole stored buffer size including the header. */
    std::uint64_t total_compressed_size = 0;
    /** Stored Blake3 raw hash bytes. */
    std::array<std::uint8_t, 32> raw_hash{};
};

/** Header magic value for FCompressedBuffer. */
inline constexpr std::uint32_t kCompressedBufferMagic = 0xB7756362U;
/** Fixed header byte size. */
inline constexpr std::size_t kCompressedBufferHeaderBytes = 64U;
/** Maximum stored compressed size accepted by the format specification. */
inline constexpr std::uint64_t kCompressedBufferMaxBytes = 1ULL << 48;

/**
 * Computes the FCompressedBuffer CRC variant over bytes.
 *
 * Polynomial 0x04C11DB7 applied MSB-first over each byte, starting register
 * initial, with no reflection and no final XOR; passing 0xFFFFFFFF yields
 * CRC-32/MPEG-2 (check value 0x0376E6E7 for "123456789").
 *
 * @param data Input bytes.
 * @param size Byte length.
 * @param initial Initial CRC register value.
 * @return Final CRC register value.
 */
std::uint32_t compute_crc32_fcompressed(std::span<const std::uint8_t> data,
                                        std::uint32_t initial = 0xFFFFFFFFU) noexcept;

/**
 * Decodes and validates one complete FCompressedBuffer header and structure.
 *
 * @param bytes Input buffer containing at least TotalCompressedSize bytes.
 * @param out_consumed Receives TotalCompressedSize on success.
 * @return Parsed header or structural/unsupported error.
 */
ValueResult<CompressedBufferHeader> decode_compressed_buffer(std::span<const std::uint8_t> bytes,
                                                             std::size_t& out_consumed);

/** One validated stored block span within an FCompressedBuffer. */
struct CompressedBufferBlock {
    /** Block byte offset relative to the buffer start. */
    std::uint64_t offset = 0;
    /** Stored block byte length. */
    std::uint64_t size = 0;
};

/**
 * Locates one validated block inside an FCompressedBuffer.
 *
 * Method None exposes exactly one implicit block at index 0 offset 64 with
 * size TotalRawSize. Other methods index the big-endian block-size table.
 *
 * @param bytes Input buffer.
 * @param index Block index.
 * @param out_consumed Receives TotalCompressedSize on success.
 * @return Block span or structural/argument error.
 */
ValueResult<CompressedBufferBlock>
decode_compressed_buffer_block(std::span<const std::uint8_t> bytes, std::uint32_t index,
                               std::size_t& out_consumed);

/**
 * Encodes one uncompressed Complete FCompressedBuffer with method None.
 *
 * Writes the fixed 64-byte big-endian header, computes RawHash with BLAKE3 and
 * the header CRC-32, and appends exactly TotalRawSize raw bytes. No codec or
 * block table is involved. RawSize is limited to 2^47 bytes so the total
 * compressed size remains within the format bound. Compressor, compression
 * level and block-size exponent bytes are written verbatim for the None
 * method; BlockCount is zero and there is no method metadata table.
 */
ValueResult<std::vector<std::uint8_t>>
encode_compressed_buffer_none(std::span<const std::uint8_t> raw, std::uint8_t compressor,
                              std::uint8_t compression_level, std::uint8_t block_size_exponent);

} // namespace libuasset
