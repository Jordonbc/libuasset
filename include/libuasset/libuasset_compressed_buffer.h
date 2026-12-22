#ifndef LIBUASSET_LIBUASSET_COMPRESSED_BUFFER_H
#define LIBUASSET_LIBUASSET_COMPRESSED_BUFFER_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Compression methods stored in an FCompressedBuffer 64-byte header. */
typedef enum lu_compressed_method {
    LU_COMPRESSED_METHOD_NONE = 0,
    LU_COMPRESSED_METHOD_OODLE = 3,
    LU_COMPRESSED_METHOD_LZ4 = 4
} lu_compressed_method;

/** Decoded FCompressedBuffer header and structural validation result.
 *
 * The header is always big-endian regardless of package byte order. Multi-byte
 * buffer fields below are already converted to host integer values. ``crc32``
 * is the stored big-endian CRC-32 and ``crc_matches`` reports whether the
 * FCompressedBuffer CRC variant (polynomial 0x04C11DB7, MSB-first, initial
 * 0xFFFFFFFF, no reflection, no final XOR) over header view bytes [8, 64)
 * matched it. The raw hash is preserved verbatim as 32 bytes; no decompression
 * or Blake3 validation is performed. */
typedef struct lu_compressed_buffer_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Header magic value (0xB7756362 on success). */
    uint32_t magic;
    /** Stored CRC-32 value. */
    uint32_t crc32;
    /** Stored method byte (see lu_compressed_method). */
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
} lu_compressed_buffer_info;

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
 * LU_ERROR_UNSUPPORTED_COMPRESSION, structural/CRC errors return
 * LU_ERROR_MALFORMED_STRUCTURE, and invalid arguments return
 * LU_ERROR_INVALID_ARGUMENT. error may be NULL.
 */
LU_API lu_status lu_compressed_buffer_decode(const uint8_t* data, size_t size,
                                             lu_compressed_buffer_info* out,
                                             size_t* out_consumed, lu_error* error);

/**
 * Computes the FCompressedBuffer CRC variant used by compressed payloads.
 *
 * Polynomial 0x04C11DB7 is applied MSB-first with initial value 0xFFFFFFFF,
 * no reflection and no final XOR (CRC-32/MPEG-2 when initial is 0xFFFFFFFF;
 * check value 0x0376E6E7 for "123456789"). Feeding header bytes [8, 64)
 * reproduces the stored FCompressedBuffer CRC.
 */
LU_API lu_status lu_crc32_mpeg(const uint8_t* data, size_t size, uint32_t initial,
                               uint32_t* out, lu_error* error);

/**
 * Decodes and validates the encoded FCompressedBuffer of one local trailer entry.
 *
 * The trailer lookup entry must use local access mode and its stored
 * CompressedSize and RawSize must agree with the FCompressedBuffer header.
 * CRC-32 and block-table validation follow lu_compressed_buffer_decode; no
 * decompression is performed. On failure out is unchanged. error may be NULL.
 */
LU_API lu_status lu_package_decode_trailer_compressed_buffer(const lu_package* package,
                                                             uint32_t entry_index,
                                                             lu_compressed_buffer_info* out,
                                                             lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_COMPRESSED_BUFFER_H */
