#ifndef LIBUASSET_ADVANCED_ASSETS_MATERIAL_ASSET_READERS_H
#define LIBUASSET_ADVANCED_ASSETS_MATERIAL_ASSET_READERS_H

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decoded optional UMaterial bForceNaniteUsage field.
 *
 * The field is a generic 4-byte bool gated by RenderingObjectVersion
 * NaniteForceMaterialUsage. When the caller gate is clear no bytes are read.
 * Other surrounding version-gated fields are not interpreted.
 */
typedef struct uasset_material_force_nanite_usage_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the gate applied and the bool field was present. */
    uint8_t has_field;
    /** Decoded bForceNaniteUsage value when has_field is nonzero. */
    uint8_t force_nanite_usage;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Offset after the decoded field relative to the input start. */
    uint64_t opaque_tail_offset;
} uasset_material_force_nanite_usage_info;

/**
 * Decodes the gated UMaterial bForceNaniteUsage generic bool.
 *
 * @param swapped Nonzero for byte-swapped encoding.
 * @param data Input bytes at the documented field position.
 * @param size Input byte count.
 * @param has_nanite_force_usage_gate Nonzero when the version gate applies.
 * @param out Output information.
 * @param out_consumed Receives 0 (gate clear) or 4 (field read).
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_material_force_nanite_usage_decode(uint8_t swapped, const uint8_t* data,
                                                       size_t size,
                                                       uint8_t has_nanite_force_usage_gate,
                                                       uasset_material_force_nanite_usage_info* out,
                                                       size_t* out_consumed, uasset_error* error);

/**
 * Encodes the 4-byte generic bool bForceNaniteUsage field into caller storage.
 *
 * force_nanite_usage must be 0 or 1 and out must have exactly four bytes in
 * the supplied byte order; outputs are unchanged on error. Only this field is
 * emitted; surrounding version-gated material fields remain opaque/caller-owned.
 */
UASSET_API uasset_status uasset_material_force_nanite_usage_encode(uint8_t swapped, uint8_t force_nanite_usage,
                                                       uint8_t* out, size_t size, uasset_error* error);

/**
 * Decoded legacy FColor material-input constant value.
 *
 * Legacy color expression-input constants store one packed FColor uint32 word
 * before the linear-color gate. The raw packed word is exposed without
 * interpreting component conventions; other input types remain opaque.
 */
typedef struct uasset_material_expression_legacy_color_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the legacy color input gate applied and a word was read. */
    uint8_t has_color_constant;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Raw packed FColor word after byte-order normalization. */
    uint32_t color_word;
    /** Offset after the decoded word relative to the input start. */
    uint64_t opaque_tail_offset;
} uasset_material_expression_legacy_color_info;

/**
 * Decodes a legacy color material-input constant FColor raw word.
 *
 * @param swapped Nonzero for byte-swapped encoding.
 * @param data Input bytes at the constant-value position.
 * @param size Input byte count.
 * @param has_legacy_color_input Nonzero when the material input is a legacy color input.
 * @param out Output information.
 * @param out_consumed Receives 0 (gate clear) or 4 (word read).
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_material_expression_legacy_color_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t has_legacy_color_input,
    uasset_material_expression_legacy_color_info* out, size_t* out_consumed, uasset_error* error);

/**
 * Encodes the legacy material-expression color constant raw FColor word.
 *
 * Writes exactly four bytes in the supplied byte order into caller storage;
 * raw packed component conventions are preserved. Outputs are unchanged on
 * error. Only this legacy word is emitted; other constant tails remain opaque.
 */
UASSET_API uasset_status uasset_material_expression_legacy_color_encode(uint8_t swapped, uint32_t color_word,
                                                            uint8_t* out, size_t size,
                                                            uasset_error* error);

/** Package-bound UMaterial inline shader-map framing result. */
typedef struct uasset_material_shader_maps_inspection {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when shader-map resource framing was decoded. */
    uint8_t has_shader_map_blocks;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Total shader-map resource block count. */
    uint32_t block_count;
    /** Export payload offset where the native UMaterial tail starts. */
    uint64_t native_tail_offset;
    /** Byte length of the native UMaterial tail. */
    uint64_t native_tail_size;
    /** Framing bytes consumed from the native tail (count plus lengths/blocks). */
    uint64_t consumed_size;
    /** Export payload offset immediately after the last opaque shader-map block. */
    uint64_t opaque_tail_offset;
    /** Native-tail bytes remaining after the shader-map block framing. */
    uint64_t opaque_tail_size;
} uasset_material_shader_maps_inspection;

/**
 * Decodes inline shader-map block ranges from a UMaterial package export.
 *
 * Requires an export whose resolved class is /Script/Engine.Material. The
 * reflected property frame is parsed with existing readers to locate the
 * native tail; the existing bounded shader-map framing decoder then reports
 * NumResourcesToSave and per-resource raw block spans. out_blocks entries are
 * export-payload-relative offsets/lengths, and at most capacity entries are
 * written while the total block count is always reported. Shader-map internals
 * remain opaque and are never decoded as codecs or platform keys.
 *
 * @param package Non-NULL package handle.
 * @param export_index Material export index.
 * @param out_blocks Optional output block range array (may be NULL only when capacity is zero).
 * @param capacity Number of available out_blocks entries.
 * @param out Output inspection information.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_package_decode_material_shader_maps(
    const uasset_package* package, uint32_t export_index, uasset_byte_range* out_blocks, uint32_t capacity,
    uasset_material_shader_maps_inspection* out, uasset_error* error);

/**
 * Decoded UAssetImportData structured record layout.
 *
 * When JSON is enabled by the version/filter gate, one FString JSON blob is
 * decoded from the record start. The raw JSON FString wire range is reported
 * without normalization, and the remaining bytes are reported as the tagged
 * property suffix. Deprecated source-path fields are not interpreted.
 */
typedef struct uasset_asset_import_data_record_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the JSON FString form is present. */
    uint8_t has_json_blob;
    /** Nonzero when bytes remain after the JSON blob for tagged properties. */
    uint8_t has_tagged_properties_tail;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Offset of the JSON FString blob relative to the input start (0 when present). */
    uint64_t json_blob_offset;
    /** Exact FString wire byte count for the JSON blob. */
    uint64_t json_blob_wire_size;
    /** Offset where the Super/tagged-property suffix begins. */
    uint64_t tagged_properties_offset;
    /** Byte count of the tagged-property suffix left opaque. */
    uint64_t tagged_properties_size;
} uasset_asset_import_data_record_info;

/**
 * Decodes UAssetImportData's optional JSON FString form and suffix bounds.
 *
 * @param swapped Nonzero for byte-swapped encoding.
 * @param data Input record bytes.
 * @param size Input byte count.
 * @param has_json_blob_gate Nonzero when the version/editor-filter gate serializes JSON.
 * @param out Output record layout.
 * @param out_json Optional output receiving UTF-8 JSON text; may be NULL to skip conversion.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_asset_import_data_record_decode(uint8_t swapped, const uint8_t* data,
                                                    size_t size, uint8_t has_json_blob_gate,
                                                    uasset_asset_import_data_record_info* out,
                                                    uasset_string* out_json, uasset_error* error);

/** Package-bound UAssetImportData record inspection result. */
typedef struct uasset_package_asset_import_data_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_asset_family value (ASSET_IMPORT_DATA). */
    uint32_t family;
    /** Nonzero when the JSON FString form is present. */
    uint8_t has_json_blob;
    /** Nonzero when bytes remain after the JSON blob for tagged properties. */
    uint8_t has_tagged_properties_tail;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Export payload byte count. */
    uint64_t payload_size;
    /** JSON FString wire offset relative to export payload start. */
    uint64_t json_blob_offset;
    /** Exact JSON FString wire byte count. */
    uint64_t json_blob_wire_size;
    /** Tagged-property suffix offset relative to export payload start. */
    uint64_t tagged_properties_offset;
    /** Tagged-property suffix byte count left opaque. */
    uint64_t tagged_properties_size;
} uasset_package_asset_import_data_info;

/**
 * Decodes the structured UAssetImportData record of a package export.
 *
 * Requires an export whose resolved class is /Script/Engine.AssetImportData.
 * The export payload is decoded with the documented gated JSON FString form;
 * the tagged-property suffix and raw JSON string bytes are preserved opaque.
 *
 * @param package Non-NULL package handle.
 * @param export_index AssetImportData export index.
 * @param has_json_blob_gate Nonzero when the version/editor-filter gate applies.
 * @param out Output inspection information.
 * @param out_json Optional output receiving UTF-8 JSON text; may be NULL.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_package_decode_asset_import_data_export(const uasset_package* package,
                                                            uint32_t export_index,
                                                            uint8_t has_json_blob_gate,
                                                            uasset_package_asset_import_data_info* out,
                                                            uasset_string* out_json, uasset_error* error);

/**
 * Description of one UAssetImportData export payload to encode.
 *
 * When has_json_blob_gate is nonzero, json_string_wire must supply the exact
 * complete serialized FString wire bytes (including its length prefix and
 * terminator) in the package byte order; the bytes are validated as one exact
 * FString and copied verbatim as the record prefix without JSON schema parsing
 * or normalization. When the gate is zero no JSON prefix may be supplied.
 * stream describes the Super reflected tagged property suffix (NULL means
 * empty). A non-CDO export appends the ordinary lazy-object GUID marker; no
 * deprecated source-path/timestamp fields are emitted.
 */
typedef struct uasset_asset_import_data_payload_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_asset_import_data_payload_desc). */
    uint32_t struct_size;
    /** Caller-supplied combined version/editor-filter JSON prefix gate. */
    uint8_t has_json_blob_gate;
    /** Nonzero when the export is a class default object (no lazy marker). */
    uint8_t is_class_default_object;
    /** Nonzero when the lazy-object marker carries a nonzero GUID. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Lazy GUID words in native host order; all zero when has_lazy_guid is zero. */
    uint32_t lazy_guid_words[4];
    /** Complete serialized JSON FString wire bytes; required only when the gate is set. */
    const uint8_t* json_string_wire;
    /** Byte count of json_string_wire. */
    size_t json_string_wire_size;
    /** Super reflected tagged property stream; NULL means an empty stream. */
    const uasset_property_stream_desc* stream;
} uasset_asset_import_data_payload_desc;

/**
 * Encodes one UAssetImportData export payload.
 *
 * Emits the optional opaque JSON FString prefix exactly as supplied, then the
 * Super reflected tagged property stream and lazy-object marker. The JSON
 * payload's semantic schema and deprecated-field migration are unresolved and
 * deliberately not interpreted. Cooked, filtered, unversioned or invalid
 * framing fails without modifying outputs. On success release out_data with
 * uasset_buffer_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_asset_import_data_payload(
    const uasset_package* package, const uasset_asset_import_data_payload_desc* desc, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Encodes one UAssetUserData-family export payload with documented base layout.
 *
 * UAssetUserData base class has no native prefix, suffix or Serialize override;
 * its tagged properties and subclass property content are carried solely by
 * the supplied reflected property stream, followed by the ordinary lazy GUID
 * marker unless the export is a class default object. Subclass native blocks
 * are not specified and must not be passed; callers using this entry point
 * assert the composition has no undocumented native payload. Cooked/filtered
 * package states and invalid marker flags fail without modifying outputs.
 */
UASSET_API uasset_status uasset_package_encode_asset_user_data_payload(const uasset_package* package,
                                                           const uasset_data_asset_payload_desc* desc,
                                                           uint8_t** out_data, size_t* out_size,
                                                           uasset_error* error);

/** Documented UAssetUserData base-class composition. */
typedef struct uasset_asset_user_data_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_asset_family value (ASSET_USER_DATA for the documented base class). */
    uint32_t family;
    /** Nonzero when the exact documented base class path was supplied. */
    uint8_t is_documented_base_class;
    /** Nonzero when a documented native prefix exists (false for base class). */
    uint8_t has_native_prefix;
    /** Nonzero when tagged property content is applicable. */
    uint8_t has_tagged_properties;
    /** Nonzero when instances are stored as tagged Instanced owner references. */
    uint8_t uses_instanced_owner_reference;
    /** Nonzero when the class has a documented Serialize override (false). */
    uint8_t has_serialize_override;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_asset_user_data_info;

/**
 * Classifies the documented /Script/Engine.AssetUserData base class.
 *
 * UAssetUserData itself has no properties and no Serialize override; concrete
 * subclasses add tagged properties and are stored by owners in tagged
 * Instanced arrays/references as separate exports. Subclass identity requires
 * class-hierarchy resolution and is not guessed here: non-base paths return
 * UASSET_ERROR_UNSUPPORTED_OPERATION.
 *
 * @param class_path NUL-terminated class path.
 * @param out Output composition.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_UNSUPPORTED_OPERATION.
 */
UASSET_API uasset_status uasset_asset_user_data_classify(const char* class_path, uasset_asset_user_data_info* out,
                                             uasset_error* error);

/** Decoded export-relative UMaterialInterface/UMaterialFunction cached stream bounds. */
typedef struct uasset_material_cached_stream_export_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Source export index. */
    uint32_t export_index;
    /** Nonzero when the saved-cached-data bool was read for the active gate. */
    uint8_t has_saved_cached_data;
    /** Decoded saved-cached-data bool value. */
    uint8_t saved_cached_data;
    /** Nonzero when a tagged cached-expression stream follows the decoded bool. */
    uint8_t has_cached_stream;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Export-payload-relative offset where the native material tail begins. */
    uint64_t native_tail_offset;
    /** Byte length of the native material tail after the base property frame. */
    uint64_t native_tail_size;
    /** Export-payload-relative offset of the cached tagged stream, or zero. */
    uint64_t cached_stream_offset;
    /** Cached tagged stream byte length including its None terminator. */
    uint64_t cached_stream_length;
    /** Bytes consumed from native_tail_offset through the cached stream/bool. */
    uint64_t consumed_size;
    /** Export-payload-relative offset after consumed bytes. */
    uint64_t opaque_tail_offset;
    /** Remaining opaque native-tail byte count after the cached stream. */
    uint64_t opaque_tail_size;
} uasset_material_cached_stream_export_info;

/**
 * Decodes export-relative cached-expression stream bounds for a material export.
 *
 * The export class must classify as UMaterialInterface, UMaterial, or
 * UMaterialFunction. The documented UObject property frame locates the native
 * material tail; the existing gated cached-data decoder then recovers the
 * saved-cached-data bool and optional FMaterialCachedExpressionData tagged
 * struct range. Trailing version-gated material bytes remain opaque and are
 * reported as opaque_tail_offset/size. Out is unchanged on failure.
 */
UASSET_API uasset_status uasset_package_decode_material_interface_cached_stream_export(
    const uasset_package* package, uint32_t export_index, uint8_t has_saved_cached_data_gate,
    uasset_material_cached_stream_export_info* out, uasset_error* error);

/** Decoded export-relative UMaterialInstance serialized cached-data bounds. */
typedef struct uasset_material_instance_cached_stream_export_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Source export index. */
    uint32_t export_index;
    /** Nonzero when the UMaterialInterface Super cached-data bool was read. */
    uint8_t has_interface_saved_cached_data;
    /** Decoded UMaterialInterface Super saved-cached-data bool value. */
    uint8_t interface_saved_cached_data;
    /** Nonzero when a Super cached-expression tagged stream follows its bool. */
    uint8_t has_interface_cached_stream;
    /** Reserved padding; zero. */
    uint8_t reserved0;
    /** Nonzero when the UMaterialInstance saved-cached-data bool was read. */
    uint8_t has_saved_cached_data;
    /** Decoded UMaterialInstance saved-cached-data bool value. */
    uint8_t saved_cached_data;
    /** Nonzero when an instance cached-data tagged stream follows its bool. */
    uint8_t has_cached_stream;
    /** Reserved padding; zero. */
    uint8_t reserved1;
    /** Export-payload-relative offset where the native material tail begins. */
    uint64_t native_tail_offset;
    /** Byte length of the native material tail after the base property frame. */
    uint64_t native_tail_size;
    /** Export-payload-relative offset of the Super cached tagged stream, or zero. */
    uint64_t interface_cached_stream_offset;
    /** Super cached tagged stream byte length including its None terminator. */
    uint64_t interface_cached_stream_length;
    /** Export-payload-relative offset of the instance cached tagged stream, or zero. */
    uint64_t cached_stream_offset;
    /** Instance cached tagged stream byte length including its None terminator. */
    uint64_t cached_stream_length;
    /** Bytes consumed from native_tail_offset through both cached streams/bools. */
    uint64_t consumed_size;
    /** Export-payload-relative offset after consumed bytes. */
    uint64_t opaque_tail_offset;
    /** Remaining opaque native-tail byte count after the cached streams. */
    uint64_t opaque_tail_size;
} uasset_material_instance_cached_stream_export_info;

/**
 * Decodes export-relative cached-data streams for a UMaterialInstance export.
 *
 * The export class must classify as MaterialInstance. The documented Super
 * UMaterialInterface cached-expression bool/stream is decoded first using
 * has_interface_saved_cached_data_gate, then the UMaterialInstance
 * saved-cached-data bool/stream using has_saved_cached_data_gate. Remaining
 * static-permutation and BasePropertyOverrides native bytes remain opaque and
 * are reported as opaque_tail_offset/size. Out is unchanged on failure.
 */
UASSET_API uasset_status uasset_package_decode_material_instance_cached_stream_export(
    const uasset_package* package, uint32_t export_index, uint8_t has_interface_saved_cached_data_gate,
    uint8_t has_saved_cached_data_gate, uasset_material_instance_cached_stream_export_info* out,
    uasset_error* error);

/** Summary of direct material subobject exports owned by one material export. */
typedef struct uasset_material_interface_subobjects_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Owner material/material-function export index. */
    uint32_t material_export_index;
    /** Number of direct child exports whose outer is the owner export. */
    uint32_t subobject_count;
    /** Number of direct children named `<OwnerName>EditorOnlyData`. */
    uint32_t editor_only_data_count;
} uasset_material_interface_subobjects_info;

/** Boundary metadata for one direct material subobject export. */
typedef struct uasset_material_interface_subobject_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Child export index. */
    uint32_t export_index;
    /** Stored child object-name FName reference. */
    uasset_name_ref object_name;
    /** Owned resolved child object-name text. */
    uasset_string name_text;
    /** Owned resolved child class-path text, preserved without subclass interpretation. */
    uasset_string class_path;
    /** Nonzero when the child name is `<OwnerName>EditorOnlyData`. */
    uint8_t is_editor_only_data;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_material_interface_subobject_info;

/**
 * Counts direct subobject exports of a material/material-function export.
 *
 * The owner must classify as UMaterialInterface, UMaterial, or
 * UMaterialFunction. Direct children are exports whose OuterIndex references
 * the owner export. This exposes expression-graph and editor-only-data export
 * boundaries without decoding undocumented expression subclass schemas.
 */
UASSET_API uasset_status uasset_package_get_material_interface_subobjects_info(
    const uasset_package* package, uint32_t material_export_index,
    uasset_material_interface_subobjects_info* out, uasset_error* error);

/**
 * Copies one direct material subobject boundary record by ordinal.
 *
 * Records follow export-table order. name_text and class_path are owned and
 * must be released with uasset_string_release. Expression subclass identity and
 * tagged schemas are not guessed; class_path is returned verbatim. Out is
 * unchanged on failure.
 */
UASSET_API uasset_status uasset_package_get_material_interface_subobject(
    const uasset_package* package, uint32_t material_export_index, uint32_t index,
    uasset_material_interface_subobject_info* out, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_MATERIAL_ASSET_READERS_H */
