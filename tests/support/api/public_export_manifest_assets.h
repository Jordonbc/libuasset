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
        "uasset_bulk_record_encode_ext",
        "encodes an extended bulk record through a growing byte vector under allocation failure"},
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
    ExportClassification{"uasset_anim_native_acl_compressed_data_decode",
                         "decodes ACL compressed data collections through allocation-failure "
                         "sensitive storage"},
    ExportClassification{"uasset_anim_native_acl_compressed_data_encode",
                         "encodes ACL clip bytes through a growing BinaryWriter under allocation "
                         "failure"},
    ExportClassification{"uasset_anim_native_compressed_data_decode",
                         "decodes compressed animation header track and scale offset collections"},
    ExportClassification{"uasset_anim_native_compressed_data_validate",
                         "validates decoded compressed animation header fields under allocation "
                         "failure guards"},
    ExportClassification{"uasset_anim_native_curve_codec_inspect",
                         "inspects codec descriptors through allocated diagnostic strings"},
    ExportClassification{"uasset_anim_native_ddc_debug_decode",
                         "decodes DDC debug frames through allocated string and byte storage"},
    ExportClassification{"uasset_anim_native_instance_flags_decode",
                         "decodes instance flag descriptors through allocated frame storage"},
    ExportClassification{"uasset_anim_native_instance_flags_encode",
                         "encodes instance flags through a growing BinaryWriter"},
    ExportClassification{"uasset_anim_native_rich_curve_decode",
                         "decodes rich curve key collections under allocation failure"},
    ExportClassification{"uasset_anim_native_rich_curve_encode",
                         "encodes rich curve key collections through a growing BinaryWriter"},
    ExportClassification{"uasset_anim_native_sequence_decode",
                         "decodes track-map, curve-name and codec collections under allocation "
                         "failure"},
    ExportClassification{"uasset_anim_native_sequence_encode",
                         "encodes compressed animation sequence regions through allocated buffers"},
    ExportClassification{"uasset_anim_native_sequence_tail_encode",
                         "encodes sequence tail payload through a growing BinaryWriter"},
    ExportClassification{"uasset_anim_native_streamable_decode",
                         "decodes streamable animation frames through allocated collections"},
    ExportClassification{"uasset_bulk_compressed_stream_decode",
                         "decodes and validates legacy compressed stream chunk tables into "
                         "heap-backed descriptors"},
    ExportClassification{"uasset_bulk_compressed_stream_encode",
                         "frames legacy compressed chunks through heap-backed chunk descriptors "
                         "and a growing BinaryWriter"},
    ExportClassification{"uasset_conformance_decode_chunk_seek_table",
                         "decodes seek-table value collections into an owned handle"},
    ExportClassification{"uasset_conformance_encode_chunk_seek_table",
                         "encodes seek-table collections through a growing BinaryWriter"},
    ExportClassification{"uasset_conformance_decode_cue_points",
                         "decodes cue-point labels into heap-backed FString storage"},
    ExportClassification{"uasset_conformance_encode_cue_points",
                         "encodes cue-point labels through a growing BinaryWriter"},
    ExportClassification{"uasset_conformance_decode_curve_table_prefix",
                         "decodes curve table prefix entries into allocated collections"},
    ExportClassification{"uasset_conformance_encode_curve_table_prefix",
                         "encodes curve table prefix through a growing BinaryWriter"},
    ExportClassification{"uasset_conformance_decode_nne_model_data",
                         "decodes NNE runtime and model collections into an owned handle"},
    ExportClassification{"uasset_conformance_encode_nne_model_data",
                         "encodes NNE model data through a growing BinaryWriter"},
    ExportClassification{"uasset_conformance_decode_streamed_audio_chunk",
                         "decodes streamed audio chunk metadata and payload through allocated "
                         "storage"},
    ExportClassification{"uasset_conformance_encode_streamed_audio_chunk",
                         "encodes streamed audio chunks through a growing BinaryWriter"},
    ExportClassification{"uasset_conformance_normalize_fbx_scene_json",
                         "decodes and re-encodes FBX scene JSON through allocated text storage"},
    ExportClassification{"uasset_conformance_validate_fbx_scene_json",
                         "decodes FBX scene JSON through allocated parsing storage"},
    ExportClassification{"uasset_mesh_packed_mip_header_decode",
                         "decodes packed mip header entries into allocated vectors"},
    ExportClassification{"uasset_mesh_packed_mip_header_encode",
                         "encodes packed mip header through a growing BinaryWriter"},
    ExportClassification{"uasset_mesh_to_mesh_vert_data_decode",
                         "decodes mesh-to-mesh vertex data through allocated collections"},
    ExportClassification{"uasset_mesh_to_mesh_vert_data_encode",
                         "encodes mesh-to-mesh vertex data through a growing BinaryWriter"},
    ExportClassification{"uasset_nanite_packed_hierarchy_node_decode",
                         "decodes Nanite hierarchy nodes into allocated node collections"},
    ExportClassification{"uasset_nanite_packed_hierarchy_node_encode",
                         "encodes Nanite hierarchy nodes through a growing BinaryWriter"},
    ExportClassification{"uasset_nanite_page_range_key_decode",
                         "decodes Nanite page range keys into allocated key collections"},
    ExportClassification{"uasset_nanite_page_range_key_encode",
                         "encodes Nanite page range keys through a growing BinaryWriter"},
    ExportClassification{"uasset_nanite_page_streaming_state_decode",
                         "decodes Nanite streaming state entries into allocated vectors"},
    ExportClassification{"uasset_nanite_page_streaming_state_encode",
                         "encodes Nanite streaming state through a growing BinaryWriter"},
    ExportClassification{"uasset_native_struct_decode_with_options",
                         "decodes native struct entries and text through allocated option storage"},
    ExportClassification{"uasset_native_struct_encode_with_options",
                         "encodes native struct values through a growing BinaryWriter"},
    ExportClassification{"uasset_native_struct_wire_size_with_options",
                         "delegates to native struct encoding through a growing BinaryWriter"},
    ExportClassification{"uasset_package_compare",
                         "collects and compares package differences through heap-backed reports"},
    ExportClassification{"uasset_package_merge",
                         "composes merged package output through allocated buffers and reports"},
    ExportClassification{"uasset_package_write_memory_with_level",
                         "writes a package into an owned growing memory buffer under allocation "
                         "failure"},
    ExportClassification{"uasset_plugin_asset_inspect",
                         "decodes plugin framing through heap-backed parsed storage"},
    ExportClassification{"uasset_plugin_asset_decode",
                         "decodes plugin payloads into heap-backed field collections and handles"},
    ExportClassification{"uasset_plugin_asset_encode",
                         "encodes plugin payload fields through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_asset_payload_set_integer_field",
                         "stores mutated scalar fields in heap-backed payload storage"},
    ExportClassification{"uasset_plugin_asset_payload_set_text_field",
                         "converts and stores mutated text fields in heap-backed payload storage"},
    ExportClassification{"uasset_plugin_asset_validate",
                         "decodes plugin framing through heap-backed parsed storage"},
    ExportClassification{"uasset_plugin_part_b_acl_database_framing_decode",
                         "decodes ACL database framing through allocated strings and collections"},
    ExportClassification{"uasset_plugin_part_b_acl_database_framing_encode",
                         "encodes ACL database framing through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_compute_graph_header_decode",
                         "decodes compute graph header collections under allocation failure"},
    ExportClassification{"uasset_plugin_part_b_compute_graph_header_encode",
                         "encodes compute graph header through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_control_rig_compact_transform_decode",
                         "decodes compact transform state through allocation-sensitive framing"},
    ExportClassification{"uasset_plugin_part_b_control_rig_compact_transform_decode_ex",
                         "decodes compact transform ex framing through allocation-sensitive "
                         "storage"},
    ExportClassification{"uasset_plugin_part_b_control_rig_compact_transform_encode",
                         "encodes compact transform through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_control_rig_compact_transform_encode_ex",
                         "encodes compact transform ex through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_control_rig_hierarchy_settings_decode",
                         "decodes hierarchy settings through allocation-sensitive framing"},
    ExportClassification{"uasset_plugin_part_b_control_rig_hierarchy_settings_encode",
                         "encodes hierarchy settings through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_control_rig_limit_enabled_decode",
                         "decodes control limit flags through allocation-sensitive framing"},
    ExportClassification{"uasset_plugin_part_b_control_rig_limit_enabled_encode",
                         "encodes control limit flags through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_control_rig_metadata_array_decode",
                         "decodes metadata array entries into allocated vectors"},
    ExportClassification{"uasset_plugin_part_b_control_rig_metadata_array_encode",
                         "encodes metadata array through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_control_rig_metadata_header_decode",
                         "decodes metadata header entries into allocated storage"},
    ExportClassification{"uasset_plugin_part_b_control_rig_metadata_header_encode",
                         "encodes metadata header through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_control_rig_metadata_scalar_decode",
                         "decodes metadata scalar entries through allocation-sensitive framing"},
    ExportClassification{"uasset_plugin_part_b_control_rig_metadata_scalar_encode",
                         "encodes metadata scalar through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_deformer_legacy_kernels_decode",
                         "decodes deformer kernel collections into allocated vectors"},
    ExportClassification{"uasset_plugin_part_b_deformer_legacy_kernels_encode",
                         "encodes deformer kernels through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_destructible_fracture_settings_decode",
                         "decodes fracture settings through allocated collections"},
    ExportClassification{"uasset_plugin_part_b_destructible_fracture_settings_encode",
                         "encodes fracture settings through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_destructible_mesh_decode",
                         "decodes destructible mesh records through allocated collections"},
    ExportClassification{"uasset_plugin_part_b_destructible_mesh_encode_save",
                         "encodes destructible mesh save framing through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_direct_soft_object_path_decode",
                         "decodes soft object path fields through allocated FString storage"},
    ExportClassification{"uasset_plugin_part_b_direct_soft_object_path_encode",
                         "encodes soft object path through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_field_path_decode",
                         "decodes field path segments into allocated segment collections"},
    ExportClassification{"uasset_plugin_part_b_ftg_material_decode",
                         "decodes FTGMaterial soft paths through allocated FString storage"},
    ExportClassification{"uasset_plugin_part_b_ftg_material_encode",
                         "encodes FTGMaterial through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_geometry_track_decode",
                         "decodes geometry track sample collections under allocation failure"},
    ExportClassification{"uasset_plugin_part_b_geometry_track_encode",
                         "encodes geometry track through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_geometry_track_streamable_decode",
                         "decodes streamable geometry track chunks into allocated vectors"},
    ExportClassification{"uasset_plugin_part_b_geometry_track_streamable_encode",
                         "encodes streamable geometry track through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_groom_cache_decode",
                         "decodes groom cache chunks into allocated vectors"},
    ExportClassification{"uasset_plugin_part_b_groom_cache_encode",
                         "encodes groom cache through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_hierarchy_elements_info_decode",
                         "decodes hierarchy element info into allocated vectors"},
    ExportClassification{"uasset_plugin_part_b_hierarchy_elements_info_encode",
                         "encodes hierarchy elements info through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_mutable_bulk_data_decode",
                         "decodes mutable bulk data through allocated framing storage"},
    ExportClassification{"uasset_plugin_part_b_mutable_bulk_data_encode",
                         "encodes mutable bulk data through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_mutable_streamable_block_decode",
                         "decodes mutable streamable blocks into allocated vectors"},
    ExportClassification{"uasset_plugin_part_b_mutable_streamable_block_encode",
                         "encodes mutable streamable block through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_pose_search_index_base_decode",
                         "decodes pose search index entries into allocated storage"},
    ExportClassification{"uasset_plugin_part_b_pose_search_index_base_encode",
                         "encodes pose search index base through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_preferred_euler_angles_decode",
                         "decodes preferred Euler angles through allocation-sensitive framing"},
    ExportClassification{"uasset_plugin_part_b_preferred_euler_angles_encode",
                         "encodes preferred Euler angles through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_rigvm_link_decode",
                         "decodes RigVM link pin paths into heap-backed FString storage"},
    ExportClassification{"uasset_plugin_part_b_rigvm_link_encode",
                         "encodes RigVM link pin paths through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_script_properties_decode",
                         "decodes script property records into allocated collections"},
    ExportClassification{"uasset_plugin_part_b_script_properties_encode",
                         "encodes script properties through a growing BinaryWriter"},
    ExportClassification{"uasset_plugin_part_b_usd_cache_version_decode",
                         "decodes USD cache version through allocation-sensitive framing"},
    ExportClassification{"uasset_plugin_part_b_usd_cache_version_encode",
                         "encodes USD cache version through a growing BinaryWriter"},
    ExportClassification{"uasset_ray_tracing_geometry_offline_header_decode",
                         "decodes ray-tracing geometry header collections into allocated vectors"},
    ExportClassification{"uasset_ray_tracing_geometry_offline_header_encode",
                         "encodes ray-tracing geometry header through a growing BinaryWriter"},
    ExportClassification{"uasset_skeletal_delta_batch_header_record_decode",
                         "decodes the opaque 10-dword skeletal delta batch header record"},
    ExportClassification{"uasset_skeletal_delta_batch_header_record_encode",
                         "encodes the opaque 10-dword skeletal delta batch header record"},
    ExportClassification{"uasset_skeletal_morph_delta_decode",
                         "decodes skeletal morph delta entries into allocated vectors"},
    ExportClassification{"uasset_skeletal_morph_delta_encode",
                         "encodes skeletal morph delta through a growing BinaryWriter"},
    ExportClassification{"uasset_static_mesh_availability_decode",
                         "decodes static mesh availability entries into allocated vectors"},
    ExportClassification{"uasset_static_mesh_availability_encode",
                         "encodes static mesh availability through a growing BinaryWriter"},
    ExportClassification{"uasset_static_mesh_section_decode",
                         "decodes static mesh section records into allocated vectors"},
    ExportClassification{"uasset_static_mesh_section_encode",
                         "encodes static mesh section through a growing BinaryWriter"},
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
    ExportClassification{"uasset_bulk_record_decode_ext",
                         "decodes fixed extended bulk-record metadata fields directly into caller "
                         "storage without allocation"},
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
                         "validates and decodes fixed USoundWave tail fields and boundaries "
                         "directly into caller storage without allocation"},
    ExportClassification{"uasset_sound_wave_sequence_decode",
                         "validates the full USoundWave sequence and reports scalar boundaries "
                         "directly into caller storage without allocation"},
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
    ExportClassification{"uasset_bulk_compression_format_from_flags",
                         "maps a stored flag mask to a constant format enum without allocation"},
    ExportClassification{"uasset_bulk_v2_compressor_format",
                         "maps a compressor name index and borrowed string to a constant format "
                         "enum without allocation"},
    ExportClassification{"uasset_conformance_chunk_seek_table_get_constant",
                         "copies one stored seek-table scalar into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_conformance_chunk_seek_table_get_info",
                         "copies already-decoded seek-table scalars into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_conformance_chunk_seek_table_get_offset",
                         "copies one stored seek-table scalar into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_conformance_chunk_seek_table_get_time",
                         "copies one stored seek-table scalar into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_conformance_classify_audio_flags",
                         "maps scalar audio flags into caller storage without allocation"},
    ExportClassification{"uasset_conformance_cue_points_count",
                         "returns an existing cue-point count without allocation"},
    ExportClassification{"uasset_conformance_cue_points_get",
                         "copies one stored cue-point record into caller storage; the C ABI "
                         "label buffer uses malloc outside tracked C++ allocation"},
    ExportClassification{"uasset_conformance_derive_gates",
                         "computes scalar version gates directly into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_conformance_nne_model_data_get_info",
                         "copies already-decoded NNE scalar counts into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_conformance_validate_enhanced_input_save_version",
                         "compares scalar save versions without allocation"},
    ExportClassification{"uasset_mesh_packed_mip_header_validate",
                         "checks stored mip header scalars into caller status without allocation"},
    ExportClassification{"uasset_package_comparison_get_byte_range",
                         "copies one stored comparison byte range into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_package_comparison_get_difference",
                         "copies one stored comparison difference into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_package_comparison_get_normalization_reason",
                         "copies stored normalization reason scalars into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_package_comparison_get_opaque_marker",
                         "copies stored opaque marker scalars into caller storage without "
                         "allocation"},
    ExportClassification{"uasset_package_comparison_get_summary",
                         "copies already-computed comparison summary scalars without allocation"},
    ExportClassification{"uasset_package_merge_report_get_auto_resolution",
                         "copies one stored auto-resolution record without allocation"},
    ExportClassification{"uasset_package_merge_report_get_conflict",
                         "copies one stored merge conflict record without allocation"},
    ExportClassification{"uasset_package_merge_report_get_output",
                         "returns a borrowed merge output buffer pointer without allocation"},
    ExportClassification{"uasset_package_merge_report_metadata_stale",
                         "checks stored metadata staleness scalar without allocation"},
    ExportClassification{"uasset_plugin_asset_classify",
                         "matches the class path against static Part A rules and fills caller "
                         "scalars without allocation"},
    ExportClassification{"uasset_plugin_asset_payload_get_class_path",
                         "copies stored class path text into the caller buffer without C++ "
                         "allocation"},
    ExportClassification{"uasset_plugin_asset_payload_get_field",
                         "copies one stored scalar field into caller storage without allocation"},
    ExportClassification{"uasset_plugin_part_b_classify",
                         "matches the class path against static Part B rules and fills caller "
                         "scalars without allocation"},
    ExportClassification{"uasset_plugin_part_b_validate",
                         "validates fixed class framing information into scalar status without "
                         "allocation"},

};

} // namespace public_export_manifest::assets_family

#endif // LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_ASSETS_H
