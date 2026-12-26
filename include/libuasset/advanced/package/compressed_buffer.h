#ifndef LIBUASSET_ADVANCED_PACKAGE_COMPRESSED_BUFFER_H
#define LIBUASSET_ADVANCED_PACKAGE_COMPRESSED_BUFFER_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Compression methods stored in an FCompressedBuffer 64-byte header. */
typedef enum uasset_compressed_method {
    UASSET_COMPRESSED_METHOD_NONE = 0,
    UASSET_COMPRESSED_METHOD_OODLE = 3,
    UASSET_COMPRESSED_METHOD_LZ4 = 4
} uasset_compressed_method;

/** Decoded FCompressedBuffer header and structural validation result.
 *
 * The header is always big-endian regardless of package byte order. Multi-byte
 * buffer fields below are already converted to host integer values. ``crc32``
 * is the stored big-endian CRC-32 and ``crc_matches`` reports whether the
 * FCompressedBuffer CRC variant (polynomial 0x04C11DB7, MSB-first, initial
 * 0xFFFFFFFF, no reflection, no final XOR) over header view bytes [8, 64)
 * followed by the method block-size table for Oodle/LZ4. The raw hash is
 * preserved verbatim as 32 bytes; no decompression or Blake3 validation is
 * performed. */
typedef struct uasset_compressed_buffer_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Header magic value (0xB7756362 on success). */
    uint32_t magic;
    /** Stored CRC-32 value. */
    uint32_t crc32;
    /** Stored method byte (see uasset_compressed_method). */
    uint8_t method;
    /** Method-specific compressor selector byte. */
    uint8_t compressor;
    /** Compression level byte. */
    uint8_t compression_level;
    /** Block size exponent (block size is 1 << exponent). */
    uint8_t block_size_exponent;
    /** Number of blocks in the metadata/block region. */
    uint32_t block_count;
    /** Uncompressed payload size in bytes. */
    uint64_t total_raw_size;
    /** Whole stored buffer size in bytes including the 64-byte header. */
    uint64_t total_compressed_size;
    /** Blake3 raw-content hash stored in the header. */
    uint8_t raw_hash[32];
    /** Nonzero when method is one of None/Oodle/LZ4. */
    uint8_t method_known;
    /** Nonzero when the stored CRC matches the computed CRC. */
    uint8_t crc_matches;
    /** Reserved padding. */
    uint8_t reserved[2];
} uasset_compressed_buffer_info;

/**
 * Decodes and structurally validates one complete FCompressedBuffer.
 *
 * The input must contain at least total_compressed_size bytes; trailing bytes
 * beyond that size are allowed. The call validates the magic value, size
 * bounds (64..2^48 and block table consistency), known method, and CRC-32.
 * Method None requires total_compressed_size == total_raw_size + 64 and no
 * block-size table; Oodle/LZ4 require a block-size table whose big-endian
 * sizes exactly cover the remaining bytes. No decompression is attempted and
 * no payload bytes are fabricated.
 *
 * On success out is filled and *out_consumed receives total_compressed_size.
 * On failure out and out_consumed are unchanged: unknown methods return
 * UASSET_ERROR_UNSUPPORTED_COMPRESSION, structural/CRC errors return
 * UASSET_ERROR_MALFORMED_STRUCTURE, and invalid arguments return
 * UASSET_ERROR_INVALID_ARGUMENT. error may be NULL.
 */
UASSET_API uasset_status uasset_compressed_buffer_decode(const uint8_t* data, size_t size,
                                             uasset_compressed_buffer_info* out, size_t* out_consumed,
                                             uasset_error* error);

/**
 * Computes the FCompressedBuffer CRC variant used by compressed payloads.
 *
 * Polynomial 0x04C11DB7 is applied MSB-first with initial value 0xFFFFFFFF,
 * no reflection and no final XOR (CRC-32/MPEG-2 when initial is 0xFFFFFFFF;
 * check value 0x0376E6E7 for "123456789"). For method None, feeding header
 * bytes [8, 64) reproduces the stored FCompressedBuffer CRC; Oodle/LZ4 include
 * the following big-endian block-size table as method metadata.
 */
UASSET_API uasset_status uasset_crc32_mpeg(const uint8_t* data, size_t size, uint32_t initial, uint32_t* out,
                               uasset_error* error);

/**
 * Decodes and validates the encoded FCompressedBuffer of one local trailer entry.
 *
 * The trailer lookup entry must use local access mode and its stored
 * CompressedSize and RawSize must agree with the FCompressedBuffer header.
 * CRC-32 and block-table validation follow uasset_compressed_buffer_decode; no
 * decompression is performed. On failure out is unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_trailer_compressed_buffer(const uasset_package* package,
                                                             uint32_t entry_index,
                                                             uasset_compressed_buffer_info* out,
                                                             uasset_error* error);

/**
 * Locates one validated block inside an FCompressedBuffer.
 *
 * For method None exactly one implicit block is exposed at index 0 with offset
 * 64 and size total_raw_size. For Oodle/LZ4 the big-endian block-size table is
 * validated and index must be below block_count; out_offset is relative to the
 * buffer start and out_size is the stored compressed block length. No
 * decompression is performed. Outputs are unchanged on error.
 *
 * @param data Input bytes containing the complete buffer.
 * @param size Input byte count.
 * @param index Block index.
 * @param out_offset Optional destination receiving block offset.
 * @param out_size Optional destination receiving block size.
 * @param error Optional structured error output.
 */
UASSET_API uasset_status uasset_compressed_buffer_get_block(const uint8_t* data, size_t size, uint32_t index,
                                                uint64_t* out_offset, uint64_t* out_size,
                                                uasset_error* error);

/**
 * Encodes one complete uncompressed FCompressedBuffer (method None).
 *
 * Writes the 64-byte big-endian header, computes RawHash with BLAKE3 and the
 * header CRC-32 over bytes [8, 64), and appends exactly raw_size bytes with no
 * block-size table. compressor, compression_level and block_size_exponent are
 * stored verbatim; BlockCount is zero. raw may be NULL only when raw_size is
 * zero. Oodle/LZ4 encoding requires codec block data and is not provided here.
 * Outputs remain unchanged on failure; out must hold at least 64 + raw_size
 * bytes.
 */
UASSET_API uasset_status uasset_compressed_buffer_encode_none(const uint8_t* raw, size_t raw_size,
                                                  uint8_t compressor, uint8_t compression_level,
                                                  uint8_t block_size_exponent, uint8_t* out,
                                                  size_t out_capacity, size_t* out_consumed,
                                                  uasset_error* error);

/**
 * Verifies the stored BLAKE3 raw-content hash for an uncompressed buffer.
 *
 * Only method None exposes raw payload bytes without decompression; the raw
 * block is hashed with BLAKE3 (32 bytes) and compared with header RawHash.
 * Oodle/LZ4 buffers return UASSET_ERROR_UNSUPPORTED_OPERATION because decompression
 * is out of scope. Outputs are unchanged on error.
 *
 * @param data Input bytes containing the complete buffer.
 * @param size Input byte count.
 * @param out_consumed Optional destination receiving TotalCompressedSize.
 * @param out_matches Required destination receiving 1 on hash match, 0 mismatch.
 * @param error Optional structured error output.
 */
UASSET_API uasset_status uasset_compressed_buffer_verify_raw_hash(const uint8_t* data, size_t size,
                                                      size_t* out_consumed, uint8_t* out_matches,
                                                      uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_COMPRESSED_BUFFER_H */
