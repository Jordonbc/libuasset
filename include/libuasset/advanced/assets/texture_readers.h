#ifndef LIBUASSET_ADVANCED_ASSETS_TEXTURE_READERS_H
#define LIBUASSET_ADVANCED_ASSETS_TEXTURE_READERS_H

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decoded UTexture base native prefix.
 *
 * UTexture writes FStripDataFlags after Super. The two stored bytes are raw;
 * bits outside the documented global strip bits are preserved in
 * unknown_global_bits. Trailing bytes, including editor-only Source data
 * boundaries and tagged property framing, remain opaque.
 */
typedef struct uasset_texture_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte. */
    uint8_t class_strip_flags;
    /** Nonzero when global bit 0 (editor-only) is set. */
    uint8_t editor_only_strip_flag;
    /** Nonzero when global bit 1 (audio visual) is set. */
    uint8_t audio_visual_strip_flag;
    /** Nonzero when global bit 2 (needed for cooking) is set. */
    uint8_t needed_for_cooking_strip_flag;
    /** Global strip bits outside the documented low three bits. */
    uint8_t unknown_global_bits;
    /** Nonzero when unknown_global_bits is nonzero. */
    uint8_t has_unknown_global_bits;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Offset where opaque trailing bytes begin. */
    uint64_t opaque_tail_offset;
    /** Byte count of opaque trailing bytes. */
    uint64_t opaque_tail_size;
} uasset_texture_native_info;

/**
 * Decodes the documented UTexture FStripDataFlags native prefix.
 *
 * @param swapped Nonzero for byte-swapped input (strip bytes are unaffected).
 * @param data Input native bytes.
 * @param size Input byte count.
 * @param out Output prefix information.
 * @param out_consumed Receives the two-byte consumed prefix count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_texture_native_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                          uasset_texture_native_info* out, size_t* out_consumed,
                                          uasset_error* error);

/**
 * Decoded UTexture2D native branch and opaque platform-block boundary.
 *
 * Always decodes FStripDataFlags and bCooked. When bCooked is true or the
 * caller reports the cooked path was already entered, decodes the following
 * bool bSerializeMipData and marks the remaining cooked platform data as an
 * opaque platform block. In the uncooked branch no platform block is present;
 * bytes after bCooked remain opaque.
 */
typedef struct uasset_texture2d_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte. */
    uint8_t class_strip_flags;
    /** Nonzero when global bit 0 (editor-only) is set. */
    uint8_t editor_only_strip_flag;
    /** Nonzero when global bit 1 (audio visual) is set. */
    uint8_t audio_visual_strip_flag;
    /** Nonzero when global bit 2 (needed for cooking) is set. */
    uint8_t needed_for_cooking_strip_flag;
    /** Global strip bits outside the documented low three bits. */
    uint8_t unknown_global_bits;
    /** Nonzero when unknown_global_bits is nonzero. */
    uint8_t has_unknown_global_bits;
    /** Decoded generic bool bCooked. */
    uint8_t b_cooked;
    /** Nonzero when the cooked branch was taken. */
    uint8_t has_cooked_branch;
    /** Nonzero when bSerializeMipData was decoded. */
    uint8_t has_serialize_mip_data;
    /** Decoded bSerializeMipData when has_serialize_mip_data is nonzero. */
    uint8_t serialize_mip_data;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Offset of the opaque cooked platform block relative to input start. */
    uint64_t cooked_platform_block_offset;
    /** Byte count of the opaque cooked platform block. */
    uint64_t cooked_platform_block_size;
    /** Offset where opaque trailing bytes begin. */
    uint64_t opaque_tail_offset;
    /** Byte count of opaque trailing bytes. */
    uint64_t opaque_tail_size;
} uasset_texture2d_native_info;

/**
 * Decodes the documented UTexture2D FStripDataFlags, bCooked branch and
 * bSerializeMipData gate.
 *
 * The cooked platform block (FTexturePlatformData::SerializeCooked) is never
 * decoded. Its documented boundary is reported and its bytes remain opaque.
 * Unresolved legacy placeholder counts and codec/platform layouts are
 * preserved exactly.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Input native tail bytes after Super.
 * @param size Input byte count.
 * @param exposed_to_cooked_path Nonzero when the caller's cooked-path marker is set.
 * @param out Output branch information.
 * @param out_consumed Receives decoded prefix bytes (6 uncooked, 10 cooked branch).
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_texture2d_native_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            uint8_t exposed_to_cooked_path,
                                            uasset_texture2d_native_info* out, size_t* out_consumed,
                                            uasset_error* error);

/**
 * Rejects any cooked UTexture2D branch for uncooked-scope processing.
 *
 * @param info Decoded UTexture2D native branch information.
 * @param error Optional structured error output.
 * @return UASSET_OK when bCooked is clear and no cooked branch was taken, or
 *         UASSET_ERROR_UNSUPPORTED_COOKED.
 */
UASSET_API uasset_status uasset_texture2d_native_validate_uncooked(const uasset_texture2d_native_info* info,
                                                       uasset_error* error);

/** Package-bound UTexture/UTexture2D export inspection result. */
typedef struct uasset_texture_export_inspection {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_asset_family value (TEXTURE or TEXTURE2D). */
    uint32_t family;
    /** Nonzero when the reflected property frame was parsed. */
    uint8_t has_property_frame;
    /** Nonzero when a texture native prefix was decoded. */
    uint8_t has_texture_prefix;
    /** Nonzero when this is UTexture2D rather than base UTexture. */
    uint8_t is_texture2d;
    /** Stored GlobalStripFlags byte when prefix is present. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte when prefix is present. */
    uint8_t class_strip_flags;
    /** Nonzero when global editor-only strip bit 0 is set. */
    uint8_t editor_only_strip_flag;
    /** Nonzero when global audio visual strip bit 1 is set. */
    uint8_t audio_visual_strip_flag;
    /** Nonzero when global needed-for-cooking strip bit 2 is set. */
    uint8_t needed_for_cooking_strip_flag;
    /** Global strip bits outside the documented low three bits. */
    uint8_t unknown_global_bits;
    /** Nonzero when unknown_global_bits is nonzero. */
    uint8_t has_unknown_global_bits;
    /** Nonzero when a cooked/editor cooked branch was identified. */
    uint8_t has_cooked_branch;
    /** Decoded bCooked for UTexture2D (0 for base Texture). */
    uint8_t b_cooked;
    /** Nonzero when a Source tagged property was located. */
    uint8_t has_source_property;
    /** Nonzero when an AssetImportData tagged property was located. */
    uint8_t has_asset_import_data_property;
    /** Nonzero when a LightingGuid tagged property was located. */
    uint8_t has_lighting_guid_property;
    /** Nonzero when opaque trailing native bytes follow the decoded prefix. */
    uint8_t has_opaque_native_tail;
    /** Nonzero when bSerializeMipData was decoded. */
    uint8_t has_serialize_mip_data;
    /** Decoded bSerializeMipData (0 when absent). */
    uint8_t serialize_mip_data;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Number of top-level reflected tagged properties. */
    uint32_t tagged_property_count;
    /** Export payload offset of the tagged property stream. */
    uint64_t tagged_stream_offset;
    /** Tagged property stream length including its terminator. */
    uint64_t tagged_stream_length;
    /** Export payload offset where the vector native tail starts. */
    uint64_t native_tail_offset;
    /** Byte length of the native tail. */
    uint64_t native_tail_size;
    /** Consumed prefix bytes within the native tail. */
    uint64_t prefix_consumed_size;
    /** Export payload offset of the opaque cooked platform block (cooked branch only). */
    uint64_t platform_block_offset;
    /** Byte length of the opaque cooked platform block. */
    uint64_t platform_block_size;
    /** Export payload offset where opaque trailing native bytes begin. */
    uint64_t opaque_tail_offset;
    /** Byte length of opaque trailing native bytes. */
    uint64_t opaque_tail_size;
    /** Export payload offset of the opaque Source property value bytes when located. */
    uint64_t source_value_offset;
    /** Byte length of the opaque Source property value bytes when located. */
    uint64_t source_value_size;
    /** Export payload offset of opaque AssetImportData value bytes when located. */
    uint64_t asset_import_data_value_offset;
    /** Byte length of opaque AssetImportData value bytes when located. */
    uint64_t asset_import_data_value_size;
    /** Export payload offset of opaque LightingGuid value bytes when located. */
    uint64_t lighting_guid_value_offset;
    /** Byte length of opaque LightingGuid value bytes when located. */
    uint64_t lighting_guid_value_size;
    /** FEditorBulkData placement branch when a Source bulk prefix was classified. */
    uint32_t source_bulk_branch;
    /** Raw FEditorBulkData flags including unknown bits. */
    uint32_t source_bulk_flags;
    /**
     * Nonzero when a StructProperty FTextureSource Source value is exactly
     * one recognized FEditorBulkData record.
     */
    uint8_t has_source_bulk_prefix;
    /** Nonzero when OffsetInFile is present in the classified prefix. */
    uint8_t has_source_bulk_offset_in_file;
    /** Nonzero when source payload lookup requires the package trailer by PayloadContentId. */
    uint8_t source_bulk_requires_trailer_lookup;
    /** Nonzero when a matching package trailer lookup entry was found. */
    uint8_t has_source_bulk_trailer_entry;
    /** Reserved padding; zero. */
    uint8_t reserved2[4];
    /** Stored OffsetInFile when has_source_bulk_offset_in_file is nonzero. */
    int64_t source_bulk_offset_in_file;
    /** Serialized raw payload byte size from the classified prefix. */
    int64_t source_bulk_payload_size;
    /** Matching trailer lookup entry index, or -1 when no prefix or entry matched. */
    int64_t source_bulk_trailer_entry_index;
    /** Raw 20-byte PayloadContentId FIoHash bytes (not byte-swapped). */
    uint8_t source_bulk_payload_content_id[20];
    /** Reserved padding; zero. */
    uint8_t reserved3[4];
} uasset_texture_export_inspection;

/**
 * Inspects one UTexture or UTexture2D package export.
 *
 * The reflected property frame is parsed with existing bounded readers to
 * recover the tagged stream and native tail. The native prefix/branch is
 * decoded according to the documented UTexture/UTexture2D order. Top-level
 * Source, AssetImportData and LightingGuid tagged properties are located only
 * as opaque value spans; their internal layouts are not parsed or normalized.
 * Cooked platform data remains opaque with only its boundary reported.
 *
 * Because the FTextureSource layout before its FEditorBulkData field is not
 * specified, classification is only performed when the tagged property is
 * the documented StructProperty FTextureSource schema and its entire value
 * span is exactly one recognizable FEditorBulkData record prefix. Any
 * non-struct property, other struct type, extra leading/trailing bytes,
 * truncated record or invalid placement leaves the source_bulk_* fields at
 * their defaults (branch and flags zero, trailer entry index -1) while the
 * opaque Source span and inspection still succeed. Trailer entries are
 * resolved by PayloadContentId through the package trailer lookup only when
 * the classified branch requires it. Payload bytes are never copied,
 * decompressed or decoded.
 *
 * @param package Non-NULL package handle.
 * @param export_index Texture or Texture2D export index.
 * @param exposed_to_cooked_path Nonzero when the caller's cooked-path marker is set.
 * @param out Output inspection result.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_package_inspect_texture_export(const uasset_package* package, uint32_t export_index,
                                                   uint8_t exposed_to_cooked_path,
                                                   uasset_texture_export_inspection* out,
                                                   uasset_error* error);

/**
 * Description of one uncooked UTexture/UTexture2D export payload to encode.
 *
 * The reflected property frame is supplied as a caller-described tagged
 * stream and ordinary lazy-object marker; native tail begins with the exact
 * two-byte FStripDataFlags. UTexture2D additionally writes the 4-byte generic
 * bool bCooked=false. Any bytes after that documented prefix are supplied by
 * the caller as opaque trailing bytes and preserved verbatim; no Source,
 * AssetImportData, LightingGuid, mip or cooked platform layout is invented.
 * Cooked branch encoding is refused by policy.
 */
typedef struct uasset_texture_export_write_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_texture_export_write_desc). */
    uint32_t struct_size;
    /** Reflected top-level tagged property stream; NULL means an empty stream. */
    const uasset_property_stream_desc* stream;
    /** Nonzero when this is UTexture2D rather than base UTexture. */
    uint8_t is_texture2d;
    /** Nonzero when the caller's exposed-to-cooked-path marker is set; refused. */
    uint8_t exposed_to_cooked_path;
    /** Stored GlobalStripFlags byte, preserved verbatim. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte, preserved verbatim. */
    uint8_t class_strip_flags;
    /** Nonzero when the export is a class default object (no lazy marker). */
    uint8_t is_class_default_object;
    /** Nonzero when the lazy-object marker carries a nonzero GUID. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Lazy GUID words in native host order; all zero when has_lazy_guid is zero. */
    uint32_t lazy_guid_words[4];
    /** Opaque trailing native bytes after the documented prefix; may be NULL when size is 0. */
    const uint8_t* opaque_tail;
    /** Byte count of opaque_tail. */
    size_t opaque_tail_size;
} uasset_texture_export_write_desc;

/**
 * Encodes the documented uncooked UTexture/UTexture2D export payload shape.
 *
 * Reflected properties and lazy marker use the standard object framing;
 * the derived native tail is FStripDataFlags (plus bCooked=false for
 * UTexture2D) followed by caller-preserved opaque bytes. Cooked indicators,
 * exposed cooked-path input, forbidden package states and inconsistent flags
 * fail closed with outputs unchanged. Release out_data with uasset_buffer_release.
 */
UASSET_API uasset_status uasset_package_encode_texture_export_payload(const uasset_package* package,
                                                          const uasset_texture_export_write_desc* desc,
                                                          uint8_t** out_data, size_t* out_size,
                                                          uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_TEXTURE_READERS_H */
