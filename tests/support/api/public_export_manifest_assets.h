// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_ASSETS_H
#define LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_ASSETS_H

#include <array>

#include "public_export_manifest_types.h"

namespace public_export_manifest::assets_family {

/** Assets-family exports physically invoked under injected allocation failure. */
inline constexpr auto GSweptExports = std::array{
    ExportClassification{
        "uasset_anim_compressed_header_decode",
        "allocates decoded track-pair and curve-name collections while parsing framing"},
    ExportClassification{
        "uasset_anim_compressed_data_decode",
        "allocates decoded animation data, track pairs and curve-name strings for the handle"},
    ExportClassification{
        "uasset_anim_compressed_inspect_bounds",
        "delegates to framing header decode whose track and curve collections allocate"},
    ExportClassification{
        "uasset_asset_import_data_decode",
        "decodes and copies heap-backed FString and UTF-8 JSON text under allocation failure"},
    ExportClassification{
        "uasset_asset_import_data_record_decode",
        "delegates to import-data JSON decoding and records wire offsets under failure"},
    ExportClassification{
        "uasset_material_shader_maps_decode",
        "stages decoded shader-map block ranges in a heap vector before committing outputs"},
    ExportClassification{
        "uasset_package_decode_anim_sequence_compressed",
        "decodes and owns track-pair and curve-name collections from compressed sequence framing"},
    ExportClassification{
        "uasset_package_decode_asset_import_data_export",
        "converts JSON FString payload text into an owned C ABI string during export decoding"},
    ExportClassification{
        "uasset_package_decode_behavior_tree_fields",
        "resolves tagged field names and validates package references through heap-backed strings"},
    ExportClassification{
        "uasset_package_decode_blackboard_data_fields",
        "parses the reflected frame and resolves tagged field names through heap-backed storage"},
    ExportClassification{"uasset_package_decode_data_asset",
                         "copies export payload bytes, tag records, names and class/object strings "
                         "into owned snapshot storage"},
    ExportClassification{
        "uasset_package_decode_data_table_row_values_resolved",
        "resolves local RowStruct schema and decodes owned row field documents into a heap handle"},
    ExportClassification{"uasset_package_decode_data_table_row_values_resolved_with_context",
                         "resolves schema nodes and caches owned row field documents while "
                         "decoding under an external context"},
    ExportClassification{"uasset_package_decode_input_action",
                         "resolves tagged arrays and copies trigger/modifier references into an "
                         "owned action handle"},
    ExportClassification{"uasset_package_decode_input_mapping_context",
                         "parses the reflected property frame and resolves mapping field metadata "
                         "through allocating strings"},
    ExportClassification{"uasset_package_decode_material_instance_cached_stream",
                         "parses the cached-data tagged stream with package name resolution and "
                         "allocates parsed tag storage"},
    ExportClassification{"uasset_package_decode_material_instance_cached_stream_export",
                         "copies the material native tail and parses cached tagged streams into "
                         "allocating temporary storage"},
    ExportClassification{"uasset_package_decode_material_interface_cached_stream",
                         "parses the cached-expression tagged stream with package name resolution "
                         "and allocates parsed tag storage"},
    ExportClassification{"uasset_package_decode_material_interface_cached_stream_export",
                         "copies the material native tail and parses the cached tagged stream into "
                         "allocating temporary storage"},
    ExportClassification{"uasset_package_decode_material_shader_maps",
                         "resolves class and property metadata and decodes shader-map block "
                         "framing with heap-backed strings"},
    ExportClassification{"uasset_package_find_material_editor_only_data_export",
                         "resolves child export names and compares derived editor-only names using "
                         "heap-backed strings"},
    ExportClassification{
        "uasset_package_get_material_interface_subobject",
        "allocates owned name and class-path C ABI strings for one material child export"},
    ExportClassification{
        "uasset_package_get_material_interface_subobjects_info",
        "collects and inspects direct child exports using heap-backed vectors and name resolution"},
    ExportClassification{"uasset_package_inspect_anim_sequence_compressed_bounds",
                         "delegates to compressed sequence decoding, which owns allocated track "
                         "and curve collections"},
    ExportClassification{"uasset_package_inspect_audio_export",
                         "resolves the audio class path and reflected properties using heap-backed "
                         "strings before native decoding"},
    ExportClassification{"uasset_package_inspect_static_mesh_export",
                         "resolves the mesh class path and reflected property names using "
                         "heap-backed strings before native decoding"},
    ExportClassification{"uasset_package_inspect_texture_export",
                         "resolves the texture class path and reflected property names using "
                         "heap-backed strings before native decoding"},
    ExportClassification{"uasset_data_asset_decode_property_value",
                         "delegates to canonical tagged value decoding and allocates an owned "
                         "property value snapshot"},
    ExportClassification{"uasset_data_asset_find_property",
                         "constructs a heap-backed lookup string for the requested property name "
                         "before comparing tags"},
    ExportClassification{
        "uasset_data_table_inspection_get_property_value",
        "decodes the stored property snapshot into an owned allocated property value handle"},
    ExportClassification{
        "uasset_data_table_row_values_get",
        "allocates an owned property value copy for the requested decoded row field"},
    ExportClassification{
        "uasset_bulk_record_encode",
        "encodes a bulk record through a growing byte vector under allocation failure"},
    ExportClassification{
        "uasset_package_replace_bulk_region",
        "stages authored bulk region bytes through a copied vector under allocation failure"},
    ExportClassification{
        "uasset_editor_bulk_data_encode",
        "encodes an editor bulk prefix through a growing byte vector under allocation failure"},
    ExportClassification{
        "uasset_bulk_record_encode_uncooked",
        "encodes an uncooked bulk record and payload through a growing byte vector under "
        "allocation failure"},
    ExportClassification{
        "uasset_compressed_buffer_encode_none",
        "encodes an uncompressed compressed-buffer record through a growing byte vector under "
        "allocation failure"},
    ExportClassification{
        "uasset_package_encode_data_asset_payload",
        "composes a DataAsset payload through allocated buffers under allocation failure"},
    ExportClassification{
        "uasset_package_encode_data_table_payload",
        "composes a DataTable payload through allocated buffers under allocation failure"},
    ExportClassification{
        "uasset_package_encode_asset_import_data_payload",
        "composes an asset import data payload through allocated buffers under allocation "
        "failure"},
    ExportClassification{
        "uasset_package_encode_asset_user_data_payload",
        "composes an asset user-data payload through allocated buffers under allocation failure"},
    ExportClassification{
        "uasset_expression_input_prefix_encode",
        "encodes an expression input native prefix into allocated bytes under allocation failure"},
    ExportClassification{
        "uasset_material_shader_maps_encode",
        "encodes material shader map blocks into allocated bytes under allocation failure"},
    ExportClassification{
        "uasset_package_encode_sound_cue_export_payload",
        "composes a SoundCue export payload through allocated buffers under allocation failure"},
    ExportClassification{
        "uasset_package_encode_sound_wave_export_payload",
        "composes a SoundWave export payload through allocated buffers under allocation failure"},
    ExportClassification{
        "uasset_package_encode_static_mesh_export_payload",
        "composes a static mesh export payload through allocated buffers under allocation failure"},
    ExportClassification{
        "uasset_package_encode_texture_export_payload",
        "composes a texture export payload through allocated buffers under allocation failure"},
    ExportClassification{"uasset_package_encode_material_cached_stream",
                         "encodes cached material stream framing through allocated buffers under "
                         "allocation failure"},
    ExportClassification{
        "uasset_material_force_nanite_usage_encode",
        "encodes a bool32 through a growing BinaryWriter under allocation failure"},
    ExportClassification{
        "uasset_material_expression_legacy_color_encode",
        "encodes an FColor word through a growing BinaryWriter under allocation failure"},
};

/** Assets-family allocation-free suffix/prefix rules. */
inline constexpr std::array<ExportRule, 0> GAllocationFreeRules{};

/** Assets-family exact-name allocation-free exemptions. */
inline constexpr auto GExactAllocationFreeExports = std::array{
    ExportClassification{"uasset_anim_compressed_data_curve_name_storage",
                         "returns the stored curve-name storage enum tag without allocation"},
    ExportClassification{
        "uasset_anim_compressed_data_get_track",
        "copies one stored track/skeleton pair struct into caller storage without allocation"},
    ExportClassification{"uasset_anim_compressed_data_get_curve_string",
                         "copies a stored curve name; the C ABI result buffer uses malloc outside "
                         "tracked C++ allocation"},
    ExportClassification{
        "uasset_anim_compressed_data_get_curve_name_ref",
        "copies one stored FName reference struct into caller storage without allocation"},
    ExportClassification{"uasset_asset_classify_class_path",
                         "matches the class path against a static table and fills a fixed caller "
                         "struct without allocation"},
    ExportClassification{
        "uasset_asset_user_data_classify",
        "matches a user-data class path against a static table and fills a fixed caller struct"},
    ExportClassification{
        "uasset_asset_export_validate_layout",
        "validates scalar layout fields and ranges in caller storage without allocation"},
    ExportClassification{
        "uasset_asset_export_validate_uncooked",
        "validates uncooked flag and layout fields in caller storage without allocation"},
    ExportClassification{
        "uasset_material_expression_legacy_color_decode",
        "decodes fixed-width scalar fields directly into caller storage without allocation"},
    ExportClassification{
        "uasset_material_force_nanite_usage_decode",
        "decodes one fixed bool32 field directly into caller storage without allocation"},
    ExportClassification{
        "uasset_material_interface_prefix_decode",
        "decodes one fixed bool32 prefix field directly into caller storage without allocation"},
    ExportClassification{
        "uasset_material_instance_prefix_decode",
        "decodes one fixed bool32 prefix field directly into caller storage without allocation"},
    ExportClassification{
        "uasset_bulk_compressed_framing_decode",
        "decodes fixed framing header fields directly into caller storage without allocation"},
    ExportClassification{"uasset_bulk_record_decode",
                         "decodes fixed bulk-record metadata fields directly into caller storage "
                         "without allocation"},
    ExportClassification{"uasset_bulk_record_validate_payload_support",
                         "validates record flag and payload support fields without allocation"},
    ExportClassification{
        "uasset_bulk_record_normalize_uncooked_flags",
        "normalizes scalar uncooked flag bits into caller storage without allocating"},
    ExportClassification{"uasset_bulk_record_validate_placement_support",
                         "validates record placement support fields without allocation"},
    ExportClassification{"uasset_compressed_buffer_decode",
                         "decodes fixed compressed-buffer header fields directly into caller "
                         "storage without allocation"},
    ExportClassification{
        "uasset_compressed_buffer_get_block",
        "parses fixed block header scalars directly into caller storage without allocation"},
    ExportClassification{
        "uasset_compressed_buffer_verify_raw_hash",
        "hashes borrowed buffer bytes and writes scalar outputs without heap allocation"},
    ExportClassification{
        "uasset_editor_bulk_data_decode",
        "decodes fixed bulk-data prefix fields directly into caller storage without allocation"},
    ExportClassification{"uasset_editor_bulk_classify",
                         "decodes fixed placement-classification fields directly into caller "
                         "storage without allocation"},
    ExportClassification{"uasset_editor_bulk_payload_content_id",
                         "hashes caller bytes into fixed BLAKE3 output storage without allocating"},
    ExportClassification{"uasset_editor_bulk_legacy_conversion_flags",
                         "translates scalar flags directly into caller storage without allocation"},
    ExportClassification{
        "uasset_packed_u32_decode",
        "decodes base-128 bytes on the stack directly into caller scalars without allocation"},
    ExportClassification{
        "uasset_packed_u64_decode",
        "decodes base-128 bytes on the stack directly into caller scalars without allocation"},
    ExportClassification{
        "uasset_ftext_mask_save_only_flags",
        "applies a scalar bitmask directly to the caller output without allocation"},
    ExportClassification{"uasset_ftext_decode_number_formatting_options",
                         "decodes fixed-width scalar numbering options directly into caller "
                         "storage without allocation"},
    ExportClassification{
        "uasset_ftext_base_get_view",
        "returns borrowed views into already-parsed FText storage without allocation"},
    ExportClassification{
        "uasset_ftext_none_get_view",
        "returns borrowed fields and views from already-parsed FText storage without allocation"},
    ExportClassification{"uasset_ftext_table_get_view",
                         "returns borrowed views and table identity from already-parsed FText "
                         "storage without allocation"},
    ExportClassification{
        "uasset_asset_preservation_get_asset_inspection",
        "copies already-resolved inspection fields into caller storage without allocation"},
    ExportClassification{"uasset_asset_preservation_get_custom_version",
                         "copies version scalars and text outputs; C ABI result buffers use malloc "
                         "outside tracked C++ allocation"},
    ExportClassification{
        "uasset_asset_preservation_get_export_payload",
        "returns a borrowed span into already-owned report payload storage without allocation"},
    ExportClassification{"uasset_asset_preservation_get_info",
                         "copies already-resolved preservation summary scalars into caller storage "
                         "without allocation"},
    ExportClassification{
        "uasset_asset_preservation_get_opaque_native",
        "returns a borrowed span into already-owned opaque native storage without allocation"},
    ExportClassification{
        "uasset_asset_preservation_get_summary_metadata",
        "copies already-resolved summary metadata fields into caller storage without allocation"},
    ExportClassification{
        "uasset_asset_preservation_get_tagged_stream",
        "returns a borrowed span into already-owned tagged stream storage without allocation"},
    ExportClassification{"uasset_audio_asset_classify",
                         "matches the class path against static audio-family rules and fills "
                         "caller scalars without allocation"},
    ExportClassification{
        "uasset_data_asset_get_asset_bundle_data",
        "copies stored tag metadata and returns a borrowed payload span without allocation"},
    ExportClassification{"uasset_data_asset_get_class_path",
                         "copies stored class path text; the C ABI result buffer uses malloc "
                         "outside tracked C++ allocation"},
    ExportClassification{
        "uasset_data_asset_get_info",
        "copies already-resolved DataAsset summary scalars into caller storage without allocation"},
    ExportClassification{"uasset_data_asset_get_object_name",
                         "copies stored object name text; the C ABI result buffer uses malloc "
                         "outside tracked C++ allocation"},
    ExportClassification{"uasset_data_asset_get_object_path",
                         "copies stored object path text; the C ABI result buffer uses malloc "
                         "outside tracked C++ allocation"},
    ExportClassification{
        "uasset_data_asset_get_property_frame",
        "copies already-resolved property frame fields into caller storage without allocation"},
    ExportClassification{"uasset_data_asset_get_property_info",
                         "copies stored tag metadata into caller storage without allocation"},
    ExportClassification{"uasset_data_asset_get_property_name",
                         "copies stored property name text; the C ABI result buffer uses malloc "
                         "outside tracked C++ allocation"},
    ExportClassification{
        "uasset_data_asset_get_property_value_bytes",
        "returns a borrowed value span into already-owned payload storage without allocation"},
    ExportClassification{
        "uasset_data_table_inspection_get_data_section_raw",
        "returns a borrowed span into already-owned data-section storage without allocation"},
    ExportClassification{
        "uasset_data_table_inspection_get_info",
        "copies already-resolved report summary scalars into caller storage without allocation"},
    ExportClassification{
        "uasset_data_table_inspection_get_property",
        "copies stored property metadata scalars into caller storage without allocation"},
    ExportClassification{"uasset_data_table_inspection_get_property_name",
                         "copies stored property name text; the C ABI result buffer uses malloc "
                         "outside tracked C++ allocation"},
    ExportClassification{
        "uasset_data_table_inspection_get_property_raw_value",
        "returns a borrowed span into already-owned property value storage without allocation"},
    ExportClassification{"uasset_data_table_inspection_get_property_type_name",
                         "copies stored type name text; the C ABI result buffer uses malloc "
                         "outside tracked C++ allocation"},
    ExportClassification{
        "uasset_data_table_inspection_get_row",
        "copies stored row metadata scalars into caller storage without allocation"},
    ExportClassification{"uasset_data_table_inspection_get_row_name",
                         "copies stored row name text; the C ABI result buffer uses malloc outside "
                         "tracked C++ allocation"},
    ExportClassification{
        "uasset_data_table_inspection_get_row_raw_bytes",
        "returns a borrowed span into already-owned row storage without allocation"},
    ExportClassification{"uasset_input_action_get_info",
                         "copies already-resolved trigger and modifier counts into caller storage "
                         "without allocation"},
    ExportClassification{
        "uasset_input_action_get_modifier",
        "copies one stored modifier package index scalar into caller storage without allocation"},
    ExportClassification{
        "uasset_input_action_get_trigger",
        "copies one stored trigger package index scalar into caller storage without allocation"},
    ExportClassification{"uasset_data_table_rows_get",
                         "copies one stored row name and stream range scalars without allocation"},
    ExportClassification{
        "uasset_data_table_rows_get_row_struct",
        "copies stored RowStruct identity scalars into caller storage without allocation"},
    ExportClassification{"uasset_package_decode_trailer_compressed_buffer",
                         "validates fixed compressed-buffer headers, CRC and block bounds into "
                         "caller scalars without allocation"},
    ExportClassification{"uasset_package_validate_editor_bulk_data",
                         "classifies fixed bulk prefixes and validates scalar placement bounds "
                         "into caller storage without allocation"},
    ExportClassification{"uasset_sound_cue_native_decode",
                         "decodes fixed strip flags and graph reference scalars directly into "
                         "caller storage without allocation"},
    ExportClassification{"uasset_sound_cue_prefix_decode",
                         "decodes fixed strip flags and graph reference scalars directly into "
                         "caller storage without allocation"},
    ExportClassification{"uasset_sound_wave_native_decode",
                         "decodes fixed flags, optional FName and trailing GUID fields directly "
                         "into caller storage without allocation"},
    ExportClassification{"uasset_sound_wave_prefix_decode",
                         "decodes fixed flag scalars and optional FName directly into caller "
                         "storage without allocation"},
    ExportClassification{
        "uasset_sound_wave_validate_uncooked",
        "checks the stored cooked scalar flag in caller storage without allocation"},
    ExportClassification{"uasset_static_mesh_native_decode",
                         "decodes fixed strip flags, references and GUID scalars directly into "
                         "caller storage without allocation"},
    ExportClassification{
        "uasset_static_mesh_native_validate_uncooked",
        "checks stored bounds and cooked scalar flags in caller storage without allocation"},
    ExportClassification{"uasset_static_mesh_prefix_decode",
                         "decodes fixed strip flags, references and GUID scalars directly into "
                         "caller storage without allocation"},
    ExportClassification{"uasset_texture2d_native_decode",
                         "decodes fixed strip flags, bool and platform-boundary scalars directly "
                         "into caller storage without allocation"},
    ExportClassification{
        "uasset_texture2d_native_validate_uncooked",
        "checks stored cooked branch and bCooked scalars in caller storage without allocation"},
    ExportClassification{"uasset_texture2d_prefix_decode",
                         "decodes fixed strip flags and bCooked scalars directly into caller "
                         "storage without allocation"},
    ExportClassification{
        "uasset_texture2d_validate_uncooked",
        "checks the stored bCooked scalar field in caller storage without allocation"},
    ExportClassification{"uasset_texture_native_decode",
                         "decodes fixed strip-flag scalars and tail bounds directly into caller "
                         "storage without allocation"},

};

} // namespace public_export_manifest::assets_family

#endif // LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_ASSETS_H
