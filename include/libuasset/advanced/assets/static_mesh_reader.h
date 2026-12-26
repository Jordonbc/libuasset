#ifndef LIBUASSET_ADVANCED_ASSETS_STATIC_MESH_READER_H
#define LIBUASSET_ADVANCED_ASSETS_STATIC_MESH_READER_H

#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Read-only report of a UStaticMesh native prefix and opaque remainder.
 *
 * The documented prefix ends at LightingGuid. Bytes after prefix_size belong
 * to Sockets, the source-model/section-info region, StaticMaterials and (when
 * b_cooked is nonzero) the cooked FStaticMeshRenderData branch. Those layouts
 * are not specified sufficiently to parse, so the whole remainder is reported
 * as one opaque tail and must be preserved without byte-level reinterpretation.
 * Reference fields are stored package indices exactly as serialized.
 */
typedef struct uasset_static_mesh_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte (never normalized). */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte (never normalized). */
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
    /** Nonzero when the older NavCollision reference field was present. */
    uint8_t has_nav_collision_ref;
    /** Decoded four-byte generic boolean bCooked. */
    uint8_t b_cooked;
    /** BodySetup object reference (stored package index). */
    int32_t body_setup_ref;
    /** NavCollision object reference when has_nav_collision_ref is nonzero. */
    int32_t nav_collision_ref;
    /** LightingGuid words A..D in logical order. */
    uint32_t lighting_guid_words[4];
    /** Nonzero when bytes follow the documented prefix. */
    uint8_t has_opaque_tail;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Byte count consumed by the documented prefix through LightingGuid. */
    uint64_t prefix_size;
    /** Offset of the unresolved trailing native region. */
    uint64_t opaque_tail_offset;
    /** Byte count of the unresolved trailing native region. */
    uint64_t opaque_tail_size;
} uasset_static_mesh_native_info;

/**
 * Decodes the documented UStaticMesh native prefix and reports its opaque tail.
 *
 * Reads FStripDataFlags, bCooked, BodySetup, the optional older NavCollision
 * reference when has_nav_collision_ref is nonzero, and LightingGuid. The
 * output bytes after that prefix are never parsed or searched; their complete
 * span is exposed as the opaque tail. Both little-endian (swapped == 0) and
 * byte-swapped big-endian (swapped != 0) inputs are supported.
 *
 * On failure *out is unchanged. This decoder does not interpret reflected
 * tagged properties, source-model bulk payloads, section-info maps,
 * StaticMaterials entries or cooked render-data internals. error may be NULL.
 */
UASSET_API uasset_status uasset_static_mesh_native_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uint8_t has_nav_collision_ref,
                                              uasset_static_mesh_native_info* out, uasset_error* error);

/**
 * Rejects a UStaticMesh native report that requires cooked-scope handling.
 *
 * UStaticMesh selects the cooked FStaticMeshRenderData branch only when
 * bCooked is true. Returns UASSET_ERROR_UNSUPPORTED_COOKED for that case,
 * UASSET_ERROR_MALFORMED_STRUCTURE for inconsistent opaque-tail bounds,
 * UASSET_ERROR_INVALID_ARGUMENT for NULL input, and UASSET_OK otherwise. The reader
 * never rewrites or normalizes any flags.
 */
UASSET_API uasset_status uasset_static_mesh_native_validate_uncooked(const uasset_static_mesh_native_info* info,
                                                         uasset_error* error);

/**
 * Package-bound UStaticMesh export inspection result.
 *
 * Reports the reflected property frame, documented native prefix fields and
 * the complete opaque tail after LightingGuid. Sockets, source-model bulk
 * data, section-info maps, StaticMaterials and cooked FStaticMeshRenderData
 * remain unparsed opaque bytes; only their enclosing export-relative span is
 * exposed. The caller supplies has_nav_collision_ref for the documented older
 * UE4 gate because the exact gate ordinal is not specified.
 */
typedef struct uasset_static_mesh_export_inspection {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_asset_family value (STATIC_MESH). */
    uint32_t family;
    /** Nonzero when reflected tagged properties were framed. */
    uint8_t has_property_frame;
    /** Nonzero when the static mesh native prefix was decoded. */
    uint8_t has_static_mesh_prefix;
    /** Nonzero when opaque bytes follow the decoded prefix. */
    uint8_t has_opaque_native_tail;
    /** Stored GlobalStripFlags byte. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte. */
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
    /** Decoded bCooked generic boolean. */
    uint8_t b_cooked;
    /** Nonzero when NavCollision reference was present for the supplied gate. */
    uint8_t has_nav_collision_ref;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Stored BodySetup package index. */
    int32_t body_setup_ref;
    /** Stored NavCollision package index when present. */
    int32_t nav_collision_ref;
    /** LightingGuid words A..D in logical order. */
    uint32_t lighting_guid_words[4];
    /** Number of top-level reflected tagged properties. */
    uint32_t tagged_property_count;
    /** Reserved padding; zero. */
    uint32_t reserved2;
    /** Complete export payload byte length. */
    uint64_t payload_size;
    /** Export payload offset of the tagged property stream. */
    uint64_t tagged_stream_offset;
    /** Tagged property stream length including its None terminator. */
    uint64_t tagged_stream_length;
    /** Export payload offset where the native tail begins. */
    uint64_t native_tail_offset;
    /** Native tail byte length. */
    uint64_t native_tail_size;
    /** Consumed native prefix bytes within the native tail. */
    uint64_t prefix_consumed_size;
    /** Export payload offset of the opaque tail after the prefix. */
    uint64_t opaque_tail_offset;
    /** Byte length of the opaque tail after the prefix. */
    uint64_t opaque_tail_size;
} uasset_static_mesh_export_inspection;

/**
 * Inspects one UStaticMesh package export.
 *
 * The reflected property frame is parsed with existing bounded readers to
 * recover the tagged stream and native tail. The documented native prefix
 * through LightingGuid is decoded; Sockets/source-model/section-info/material
 * and render-data bytes remain one opaque span. Cooked scope is not parsed and
 * must be rejected by the caller through uasset_static_mesh_native_validate_uncooked.
 * Outputs are unchanged on failure; error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param export_index StaticMesh export index.
 * @param has_nav_collision_ref Nonzero when the older NavCollision gate applies.
 * @param out Output inspection result.
 * @param error Optional error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_package_inspect_static_mesh_export(const uasset_package* package,
                                                       uint32_t export_index,
                                                       uint8_t has_nav_collision_ref,
                                                       uasset_static_mesh_export_inspection* out,
                                                       uasset_error* error);

/**
 * Description of one uncooked UStaticMesh export payload to encode.
 *
 * The reflected tagged stream and lazy marker use the standard object framing;
 * the derived native prefix contains exact FStripDataFlags, bCooked=false,
 * BodySetup reference, optional gated NavCollision reference and LightingGuid.
 * Sockets, source-model/section-info/static-material layout and render-data
 * bytes are specification-blocked; callers supply that entire remainder as
 * opaque bytes preserved verbatim. Cooked render data cannot be emitted.
 */
typedef struct uasset_static_mesh_export_write_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_static_mesh_export_write_desc). */
    uint32_t struct_size;
    /** Reflected top-level tagged property stream; NULL means an empty stream. */
    const uasset_property_stream_desc* stream;
    /** Stored BodySetup package index. */
    int32_t body_setup_ref;
    /** Stored NavCollision package index when has_nav_collision_ref is nonzero. */
    int32_t nav_collision_ref;
    /** LightingGuid words A..D in logical order. */
    uint32_t lighting_guid_words[4];
    /** Stored GlobalStripFlags byte, preserved verbatim. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte, preserved verbatim. */
    uint8_t class_strip_flags;
    /** Nonzero when the older NavCollision gate applies. */
    uint8_t has_nav_collision_ref;
    /** Nonzero when the export is a class default object (no lazy marker). */
    uint8_t is_class_default_object;
    /** Nonzero when the lazy-object marker carries a nonzero GUID. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Lazy GUID words in native host order; all zero when has_lazy_guid is zero. */
    uint32_t lazy_guid_words[4];
    /** Opaque trailing native bytes after LightingGuid; may be NULL when size is 0. */
    const uint8_t* opaque_tail;
    /** Byte count of opaque_tail. */
    size_t opaque_tail_size;
} uasset_static_mesh_export_write_desc;

/**
 * Encodes the documented uncooked UStaticMesh export payload prefix shape.
 *
 * Emits reflected properties, lazy marker and the fully specified native
 * prefix through LightingGuid, followed by caller-owned opaque bytes. Cooked
 * branch indicators are not accepted. Invalid flags, missing opaque bytes,
 * forbidden package states and malformed framing fail with outputs unchanged.
 * Release out_data with uasset_buffer_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_static_mesh_export_payload(
    const uasset_package* package, const uasset_static_mesh_export_write_desc* desc, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_ASSETS_STATIC_MESH_READER_H */
