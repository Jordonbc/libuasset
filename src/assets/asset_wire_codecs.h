// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/asset_payload_write.h"
#include "core/error.h"
#include "core/parse_limits.h"
#include "package/package.h"

namespace libuasset::asset_wire {

/** Default error section for the shared asset wire codecs. */
inline constexpr const char* GWireSection = "asset-types";
/** Default section for the shared asset writer tail encoders. */
inline constexpr const char* GWriteSection = "asset-wire-write";

/** Documented asset family slug shared with the public classification enum. */
enum class AssetFamily : std::uint32_t {
    unknown = 0,
    data_asset = 1,
    primary_data_asset = 2,
    data_table = 3,
    material_interface = 4,
    material = 5,
    material_function = 6,
    material_instance = 7,
    material_expression = 8,
    asset_user_data = 9,
    asset_import_data = 10,
    texture = 11,
    texture2d = 12,
    static_mesh = 13,
    skeleton = 14,
    skeletal_mesh = 15,
    anim_sequence_base = 16,
    anim_sequence = 17,
    sound_wave = 18,
    sound_cue = 19,
    sound_base = 20,
    widget_bg_class = 21,
    widget_tree = 22,
    user_widget = 23,
    behavior_tree = 24,
    blackboard_data = 25,
    input_mapping_context = 26,
    input_action = 27,
    world = 28,
    level = 29,
    world_partition = 30,
    actor = 31,
    actor_component = 32,
    level_instance = 33,
    world_data_layers = 34,
    data_layer_instance = 35,
    world_settings = 36,
    world_composition = 37,
    level_sequence = 38,
    control_rig = 39,
    niagara = 40,
};

/** Composition flags for one asset class family. */
struct AssetClassInfo {
    AssetFamily family = AssetFamily::unknown;
    bool has_tagged_properties = false;
    bool has_native_prefix = false;
    bool has_opaque_native_block = false;
    bool requires_schema = false;
    bool reject_if_cooked = false;
};

/** Classifies one dotted class path into a documented asset family. */
AssetClassInfo classify_asset_class(std::string_view class_path);

/** Decodes UAssetImportData's optional JSON FString blob prefix. */
ValueResult<std::string> decode_import_data_json(bool byte_swapped,
                                                 std::span<const std::uint8_t> bytes,
                                                 bool has_json_blob, std::size_t& out_consumed,
                                                 const char* section = GWireSection);

/** Opaque length-delimited block range relative to input start. */
struct OpaqueRange {
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

/** Decoded UMaterial inline shader-map framing. */
struct ShaderMapsDecodeResult {
    std::uint32_t block_count = 0;
    std::uint64_t consumed = 0;
    std::vector<OpaqueRange> blocks;
};

/** Decodes NumResourcesToSave and its opaque length-delimited blocks. */
ValueResult<ShaderMapsDecodeResult>
decode_material_shader_maps(bool byte_swapped, std::span<const std::uint8_t> bytes,
                            const ParseLimits& limits = ParseLimits{},
                            const char* section = GWireSection);

/** Encodes NumResourcesToSave and opaque blocks in the supplied byte order. */
ValueResult<std::vector<std::uint8_t>> encode_material_shader_maps(
    bool byte_swapped, std::span<const std::span<const std::uint8_t>> blocks,
    const ParseLimits& limits = ParseLimits{}, const char* section = GWriteSection);

/** Decoded FExpressionInput native prefix. */
struct ExpressionInputPrefix {
    std::int32_t expression_ref = 0;
    std::int32_t output_index = 0;
    bool has_input_name = false;
    NameRef input_name{};
    std::array<std::int32_t, 5> masks{};
    bool has_use_constant = false;
    bool use_constant = false;
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Decodes the documented FExpressionInput prefix and opaque-tail boundary. */
ValueResult<ExpressionInputPrefix>
decode_expression_input_prefix(bool byte_swapped, std::span<const std::uint8_t> bytes,
                               bool pins_store_fname, bool material_input,
                               const char* section = GWireSection);

/** Encodes one four-byte word in the requested byte order. */
std::array<std::uint8_t, 4> encode_word32(bool byte_swapped, std::uint32_t word) noexcept;

/** Description of one FExpressionInput prefix and opaque constant tail. */
struct ExpressionInputWriteDesc {
    std::int32_t expression_ref = 0;
    std::int32_t output_index = 0;
    NameRef input_name{};
    std::array<std::int32_t, 5> masks{};
    bool pins_store_fname = false;
    bool material_input = false;
    bool use_constant = false;
    std::span<const std::uint8_t> opaque_tail;
};

/** Encodes the documented FExpressionInput prefix plus opaque tail. */
ValueResult<std::vector<std::uint8_t>>
encode_expression_input_prefix(bool byte_swapped, const ExpressionInputWriteDesc& desc,
                               const char* section = GWriteSection);

/** Decoded USoundWave flag word classification. */
struct SoundWaveFlagsInfo {
    std::uint32_t flags = 0;
    std::uint32_t unknown_flags = 0;
    bool has_unknown_flags = false;
    bool is_cooked = false;
    bool has_owner_loading_behavior = false;
    std::uint8_t loading_behavior = 0;
};

/** Classifies a serialized USoundWave Flags word. */
SoundWaveFlagsInfo classify_sound_wave_flags(std::uint32_t flags) noexcept;

/** Decoded UMaterialInterface cached-data prefix. */
struct MaterialInterfacePrefix {
    bool has_saved_cached_expression_data = false;
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Decodes bSavedCachedExpressionData when the caller gate applies. */
ValueResult<MaterialInterfacePrefix>
decode_material_interface_prefix(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                 bool has_saved_cached_data_gate,
                                 const char* section = GWireSection);

/** Decoded UStaticMesh native prefix through LightingGuid. */
struct StaticMeshPrefix {
    std::uint8_t global_strip_flags = 0;
    std::uint8_t class_strip_flags = 0;
    std::uint8_t editor_only_strip_flag = 0;
    std::uint8_t audio_visual_strip_flag = 0;
    std::uint8_t needed_for_cooking_strip_flag = 0;
    std::uint8_t unknown_global_bits = 0;
    std::uint8_t has_unknown_global_bits = 0;
    bool b_cooked = false;
    bool has_nav_collision_ref = false;
    std::int32_t body_setup_ref = 0;
    std::int32_t nav_collision_ref = 0;
    std::uint32_t lighting_guid_words[4] = {0U, 0U, 0U, 0U};
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Decodes the UStaticMesh strip-flags and bCooked prefix without the remaining body prefix. */
ValueResult<StaticMeshPrefix> decode_static_mesh_header_prefix(bool byte_swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               const char* section = GWireSection);

/** Decodes the UAnimSequence bSerializeCompressedData flag prefix. */
ValueResult<bool> decode_anim_sequence_compressed_flag(bool byte_swapped,
                                                       std::span<const std::uint8_t> bytes,
                                                       const char* section = GWireSection);

/** Decodes the UStaticMesh prefix and opaque-tail boundary. */
ValueResult<StaticMeshPrefix> decode_static_mesh_prefix(bool byte_swapped,
                                                        std::span<const std::uint8_t> bytes,
                                                        bool has_nav_collision_ref,
                                                        const char* section = GWireSection);

/** Decoded USoundWave native prefix (Flags plus optional legacy compression FName). */
struct SoundWavePrefix {
    SoundWaveFlagsInfo flags;
    bool has_legacy_compression_name = false;
    NameRef legacy_compression_name{};
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Decodes USoundWave Flags and the optional legacy compression FName. */
ValueResult<SoundWavePrefix> decode_sound_wave_prefix(bool byte_swapped,
                                                      std::span<const std::uint8_t> bytes,
                                                      bool has_legacy_compression_name,
                                                      const char* section = GWireSection);

/** Decoded USoundCue structured prefix. */
struct SoundCuePrefix {
    std::uint8_t global_strip_flags = 0;
    std::uint8_t class_strip_flags = 0;
    std::uint8_t editor_only_strip_flag = 0;
    std::uint8_t audio_visual_strip_flag = 0;
    std::uint8_t needed_for_cooking_strip_flag = 0;
    std::uint8_t unknown_global_bits = 0;
    std::uint8_t has_unknown_global_bits = 0;
    bool has_strip_flags = false;
    bool has_sound_cue_graph = false;
    bool has_strip_and_graph = false;
    std::int32_t sound_cue_graph_ref = 0;
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Decodes the gated USoundCue strip flags and SoundCueGraph reference. */
ValueResult<SoundCuePrefix> decode_sound_cue_prefix(bool byte_swapped,
                                                    std::span<const std::uint8_t> bytes,
                                                    bool has_strip_and_graph,
                                                    const char* section = GWireSection);

/** Sequence gates for decoding one USoundWave native tail. */
struct SoundWaveNativeDecodeOptions {
    bool has_legacy_compression_name = false;
    bool serialize_cue_points = false;
    bool use_editor_bulk_data = false;
    bool streaming_disabled = false;
    bool supports_streaming = true;
    bool object_reference_collector = false;
    bool is_streaming_sound = false;
    bool should_stream_sound = false;
    bool cooking_save = false;
};

/** Decoded USoundWave native tail and its documented field boundaries. */
struct SoundWaveNativeTail {
    SoundWaveFlagsInfo flags;
    bool has_legacy_compression_name = false;
    NameRef legacy_compression_name{};
    std::uint64_t cue_points_offset = 0;
    std::uint64_t opaque_payload_size = 0;
    bool has_opaque_payload = false;
    std::uint64_t compressed_data_guid_offset = 0;
    Guid compressed_data_guid{};
    bool has_cue_points = false;
    std::uint64_t cue_point_count = 0;
    std::uint64_t cue_points_size = 0;
    bool has_cooked_format_container = false;
    std::uint64_t format_count = 0;
    std::uint64_t cooked_format_container_size = 0;
    bool has_raw_payload = false;
    std::uint64_t raw_payload_offset = 0;
    std::uint64_t raw_payload_size = 0;
    bool has_streamed_platform_data = false;
    std::uint64_t streamed_chunk_count = 0;
    std::uint64_t streamed_platform_data_offset = 0;
    std::uint64_t streamed_platform_data_size = 0;
    std::size_t consumed = 0;
};

/** Decodes the USoundWave native tail using explicit sequence gates. */
ValueResult<SoundWaveNativeTail>
decode_sound_wave_native_tail(bool byte_swapped, std::span<const std::uint8_t> bytes,
                              const SoundWaveNativeDecodeOptions& options,
                              const char* section = GWireSection);

/** Decodes the legacy uncooked USoundWave native tail with default gates. */
ValueResult<SoundWaveNativeTail> decode_sound_wave_native_tail(bool byte_swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               bool has_legacy_compression_name,
                                                               const char* section = GWireSection);

/** Description of one uncooked USoundWave native tail to encode. */
struct SoundWaveNativeWriteDesc {
    std::uint32_t flags = 0;
    bool has_legacy_compression_name = false;
    bool use_editor_bulk_data = false;
    NameRef legacy_compression_name{};
    std::span<const std::uint8_t> opaque_payload;
    std::array<std::uint32_t, 4> compressed_data_guid_words{};
};

/** Encodes the USoundWave native tail bytes in package byte order. */
ValueResult<std::vector<std::uint8_t>>
encode_sound_wave_native_tail(bool byte_swapped, const SoundWaveNativeWriteDesc& desc,
                              const char* section = GWriteSection);

/** Description of one USoundCue native prefix and opaque tail to encode. */
struct SoundCueNativeWriteDesc {
    std::uint8_t global_strip_flags = 0;
    std::uint8_t class_strip_flags = 0;
    bool has_strip_and_graph_gate = false;
    std::int32_t sound_cue_graph_ref = 0;
    std::span<const std::uint8_t> opaque_tail;
};

/** Encodes the USoundCue native prefix and opaque tail bytes. */
ValueResult<std::vector<std::uint8_t>>
encode_sound_cue_native_tail(bool byte_swapped, const SoundCueNativeWriteDesc& desc,
                             const char* section = GWriteSection);

/** Description of one uncooked UStaticMesh native prefix and opaque tail to encode. */
struct StaticMeshNativeWriteDesc {
    std::uint8_t global_strip_flags = 0;
    std::uint8_t class_strip_flags = 0;
    std::int32_t body_setup_ref = 0;
    bool has_nav_collision_ref = false;
    std::int32_t nav_collision_ref = 0;
    std::array<std::uint32_t, 4> lighting_guid_words{};
    std::span<const std::uint8_t> opaque_tail;
};

/** Encodes the uncooked UStaticMesh native prefix (through LightingGuid) and opaque tail. */
ValueResult<std::vector<std::uint8_t>>
encode_static_mesh_native_tail(bool byte_swapped, const StaticMeshNativeWriteDesc& desc,
                               const char* section = GWriteSection);

} // namespace libuasset::asset_wire
