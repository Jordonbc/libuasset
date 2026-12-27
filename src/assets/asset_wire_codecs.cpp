// SPDX-License-Identifier: MPL-2.0

#include "assets/asset_wire_codecs.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "format/binary_io.h"
#include "format/binary_types.h"

namespace {

using libuasset::bounded_limit;
using libuasset::ErrorCategory;
using libuasset::ValueResult;

constexpr std::size_t GMaxListEntries = 1U << 20;
constexpr std::uint64_t GMinShaderMapEntryBytes = 4U;
constexpr std::size_t GMaxExpressionInputTailBytes = 16U << 20;
constexpr std::uint32_t GMaxResourceLength = std::numeric_limits<std::int32_t>::max();
constexpr std::uint64_t GGuidSize = 16U;
constexpr std::uint8_t GStripDocumentedGlobalMask = 0x07U;
constexpr std::uint8_t GStripEditorOnlyBit = 0x01U;
constexpr std::uint8_t GStripAudioVisualBit = 0x02U;
constexpr std::uint8_t GStripNeededForCookingBit = 0x04U;

/** Builds one malformed-structure error attributed to the caller section. */
std::unexpected<libuasset::Error> malformed(const char* message, const char* section) {
    return std::unexpected(
        libuasset::make_error(ErrorCategory::malformed_structure, message, section));
}

/** Builds one invalid-argument error attributed to the caller section. */
std::unexpected<libuasset::Error> invalid(const char* message, const char* section) {
    return std::unexpected(
        libuasset::make_error(ErrorCategory::invalid_argument, message, section));
}

/** Classifies the documented FStripDataFlags global byte bits. */
void classify_strip_flags(std::uint8_t global_flags, std::uint8_t& editor_only,
                          std::uint8_t& audio_visual, std::uint8_t& needed_for_cooking,
                          std::uint8_t& unknown_global, std::uint8_t& has_unknown) noexcept {
    editor_only = (global_flags & GStripEditorOnlyBit) != 0U ? 1U : 0U;
    audio_visual = (global_flags & GStripAudioVisualBit) != 0U ? 1U : 0U;
    needed_for_cooking = (global_flags & GStripNeededForCookingBit) != 0U ? 1U : 0U;
    unknown_global = static_cast<std::uint8_t>(global_flags & ~GStripDocumentedGlobalMask);
    has_unknown = unknown_global != 0U ? 1U : 0U;
}

/** Parses an FString into UTF-8 and reports the consumed wire bytes. */
ValueResult<std::string> read_fstring_utf8(libuasset::BinaryReader& reader,
                                           const libuasset::ParseLimits& limits,
                                           std::size_t& out_consumed) {
    ValueResult<libuasset::FString> json = reader.read_fstring(limits);
    if (!json) {
        return std::unexpected(json.error());
    }
    out_consumed = static_cast<std::size_t>(reader.position());
    return json->to_utf8();
}

/** Validates that one resource block fits the signed length wire field. */
ValueResult<bool> validate_resource_block(std::span<const std::uint8_t> block,
                                          const char* section) {
    if (block.size() > static_cast<std::size_t>(GMaxResourceLength)) {
        return invalid("Shader map resource block is missing or oversized", section);
    }
    return true;
}

} // namespace

libuasset::asset_wire::AssetClassInfo
libuasset::asset_wire::classify_asset_class(std::string_view path) {
    // Rows follow the documented asset family classification table.
    struct Row {
        const char* path;
        AssetFamily family;
        bool tagged;
        bool native_prefix;
        bool opaque_block;
        bool requires_schema;
        bool reject_cooked;
    };
    constexpr std::array<Row, 40> rows = {{
        {"/Script/Engine.DataAsset", AssetFamily::data_asset, true, false, false, false, false},
        {"/Script/Engine.PrimaryDataAsset", AssetFamily::primary_data_asset, true, false, false,
         false, false},
        {"/Script/Engine.DataTable", AssetFamily::data_table, true, true, true, true, false},
        {"/Script/Engine.MaterialInterface", AssetFamily::material_interface, true, true, true,
         false, false},
        {"/Script/Engine.Material", AssetFamily::material, true, true, true, false, false},
        {"/Script/Engine.MaterialFunction", AssetFamily::material_function, true, true, true, false,
         false},
        {"/Script/Engine.MaterialInstance", AssetFamily::material_instance, true, true, true, false,
         false},
        {"/Script/Engine.MaterialInstanceConstant", AssetFamily::material_instance, true, true,
         true, false, false},
        {"/Script/Engine.MaterialExpression", AssetFamily::material_expression, true, false, false,
         false, false},
        {"/Script/Engine.AssetUserData", AssetFamily::asset_user_data, true, false, false, false,
         false},
        {"/Script/Engine.AssetImportData", AssetFamily::asset_import_data, true, true, false, false,
         false},
        {"/Script/Engine.Texture", AssetFamily::texture, true, true, false, false, true},
        {"/Script/Engine.Texture2D", AssetFamily::texture2d, true, true, true, false, true},
        {"/Script/Engine.StaticMesh", AssetFamily::static_mesh, true, true, true, false, true},
        {"/Script/Engine.Skeleton", AssetFamily::skeleton, true, true, true, false, false},
        {"/Script/Engine.SkeletalMesh", AssetFamily::skeletal_mesh, true, true, true, false, true},
        {"/Script/Engine.AnimSequenceBase", AssetFamily::anim_sequence_base, true, true, true,
         false, false},
        {"/Script/Engine.AnimSequence", AssetFamily::anim_sequence, true, true, true, false, false},
        {"/Script/Engine.SoundWave", AssetFamily::sound_wave, true, true, true, false, true},
        {"/Script/Engine.SoundCue", AssetFamily::sound_cue, true, true, false, false, false},
        {"/Script/Engine.SoundBase", AssetFamily::sound_base, true, false, false, false, false},
        {"/Script/UMG.WidgetBlueprintGeneratedClass", AssetFamily::widget_bg_class, true, true,
         true, false, false},
        {"/Script/UMG.WidgetTree", AssetFamily::widget_tree, true, false, false, false, false},
        {"/Script/UMG.UserWidget", AssetFamily::user_widget, true, false, false, false, false},
        {"/Script/AIModule.BehaviorTree", AssetFamily::behavior_tree, true, false, false, false,
         false},
        {"/Script/AIModule.BlackboardData", AssetFamily::blackboard_data, true, false, false, false,
         false},
        {"/Script/EnhancedInput.InputMappingContext", AssetFamily::input_mapping_context, true,
         false, true, false, false},
        {"/Script/EnhancedInput.InputAction", AssetFamily::input_action, true, false, false, false,
         false},
        {"/Script/Engine.World", AssetFamily::world, true, true, true, false, false},
        {"/Script/Engine.Level", AssetFamily::level, true, true, true, false, false},
        {"/Script/Engine.WorldPartition", AssetFamily::world_partition, true, true, false, false,
         false},
        {"/Script/Engine.Actor", AssetFamily::actor, true, true, false, false, false},
        {"/Script/Engine.ActorComponent", AssetFamily::actor_component, true, true, false, false,
         false},
        {"/Script/Engine.LevelInstance", AssetFamily::level_instance, true, true, false, false,
         false},
        {"/Script/Engine.WorldDataLayers", AssetFamily::world_data_layers, true, true, false, false,
         false},
        {"/Script/Engine.DataLayerInstance", AssetFamily::data_layer_instance, true, true, false,
         false, false},
        {"/Script/Engine.WorldSettings", AssetFamily::world_settings, true, true, false, false,
         false},
        {"/Script/Engine.WorldComposition", AssetFamily::world_composition, true, true, true, false,
         false},
        {"/Script/LevelSequence.LevelSequence", AssetFamily::level_sequence, true, true, true,
         false, false},
        {"/Script/ControlRig.ControlRig", AssetFamily::control_rig, true, true, true, false, false},
    }};
    for (const Row& row : rows) {
        if (path == row.path) {
            AssetClassInfo info;
            info.family = row.family;
            info.has_tagged_properties = row.tagged;
            info.has_native_prefix = row.native_prefix;
            info.has_opaque_native_block = row.opaque_block;
            info.requires_schema = row.requires_schema;
            info.reject_if_cooked = row.reject_cooked;
            return info;
        }
    }
    AssetClassInfo info;
    if (path.find("Niagara") != std::string_view::npos) {
        info.family = AssetFamily::niagara;
        info.has_tagged_properties = true;
        info.has_opaque_native_block = true;
    }
    return info;
}

libuasset::ValueResult<std::string> libuasset::asset_wire::decode_import_data_json(
    bool byte_swapped, std::span<const std::uint8_t> bytes, bool has_json_blob,
    std::size_t& out_consumed, const char* section) {
    if (!has_json_blob) {
        out_consumed = 0U;
        return std::string();
    }
    BinaryReader reader(bytes, byte_swapped);
    const ValueResult<std::string> text = read_fstring_utf8(reader, ParseLimits{}, out_consumed);
    if (!text) {
        return std::unexpected(make_error(text.error().category, text.error().message, section));
    }
    return text;
}

libuasset::ValueResult<libuasset::asset_wire::ShaderMapsDecodeResult>
libuasset::asset_wire::decode_material_shader_maps(bool byte_swapped,
                                                   std::span<const std::uint8_t> bytes,
                                                   const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, byte_swapped);
    std::int32_t count = 0;
    Status status = reader.read_i32(count);
    const std::size_t max_entries = bounded_limit(effective_max_entries(limits), GMaxListEntries);
    if (!status || count < 0 || static_cast<std::uint32_t>(count) > max_entries) {
        return malformed("Shader map resource count is invalid", section);
    }
    if (static_cast<std::uint64_t>(count) > reader.remaining() / GMinShaderMapEntryBytes) {
        return malformed("Shader map resource count exceeds remaining bytes", section);
    }
    ShaderMapsDecodeResult result;
    result.block_count = static_cast<std::uint32_t>(count);
    for (std::int32_t index = 0; index < count; ++index) {
        std::int32_t byte_length = 0;
        status = reader.read_i32(byte_length);
        if (!status || byte_length < 0) {
            return malformed("Shader map resource length is invalid", section);
        }
        const std::uint64_t offset = reader.position();
        const std::uint64_t length = static_cast<std::uint64_t>(byte_length);
        if (length > reader.remaining()) {
            return malformed("Shader map resource bytes are truncated", section);
        }
        status = reader.skip(length);
        if (!status) {
            return malformed("Shader map resource bytes are truncated", section);
        }
        OpaqueRange range;
        range.offset = offset;
        range.size = length;
        result.blocks.push_back(range);
    }
    result.consumed = reader.position();
    return result;
}

libuasset::ValueResult<std::vector<std::uint8_t>>
libuasset::asset_wire::encode_material_shader_maps(
    bool byte_swapped, std::span<const std::span<const std::uint8_t>> blocks,
    const ParseLimits& limits, const char* section) {
    const std::size_t max_entries = bounded_limit(effective_max_entries(limits), GMaxListEntries);
    if (blocks.size() > max_entries) {
        return invalid("Shader map resource count exceeds configured limits", section);
    }
    for (std::span<const std::uint8_t> block : blocks) {
        const ValueResult<bool> valid = validate_resource_block(block, section);
        if (!valid) {
            return std::unexpected(valid.error());
        }
    }
    BinaryWriter writer(byte_swapped);
    writer.write_i32(static_cast<std::int32_t>(blocks.size()));
    for (std::span<const std::uint8_t> block : blocks) {
        writer.write_i32(static_cast<std::int32_t>(block.size()));
        if (!block.empty()) {
            writer.write_bytes(block);
        }
    }
    return writer.take_bytes();
}

libuasset::ValueResult<libuasset::asset_wire::ExpressionInputPrefix>
libuasset::asset_wire::decode_expression_input_prefix(bool byte_swapped,
                                                      std::span<const std::uint8_t> bytes,
                                                      bool pins_store_fname, bool material_input,
                                                      const char* section) {
    BinaryReader reader(bytes, byte_swapped);
    ExpressionInputPrefix result;
    if (!reader.read_i32(result.expression_ref)) {
        return malformed("ExpressionInput reference is truncated", section);
    }
    if (!reader.read_i32(result.output_index)) {
        return malformed("ExpressionInput OutputIndex is truncated", section);
    }
    if (pins_store_fname) {
        if (!reader.read_name_ref(result.input_name)) {
            return malformed("ExpressionInput InputName is truncated", section);
        }
        result.has_input_name = true;
    }
    for (std::int32_t& mask : result.masks) {
        if (!reader.read_i32(mask)) {
            return malformed("ExpressionInput mask field is truncated", section);
        }
    }
    if (material_input) {
        bool use_constant = false;
        if (!reader.read_bool32(use_constant)) {
            return malformed("ExpressionInput UseConstant bool is truncated or invalid", section);
        }
        result.has_use_constant = true;
        result.use_constant = use_constant;
    }
    result.opaque_tail_offset = reader.position();
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

std::array<std::uint8_t, 4> libuasset::asset_wire::encode_word32(bool byte_swapped,
                                                                 std::uint32_t word) noexcept {
    std::array<std::uint8_t, 4> bytes{};
    if (byte_swapped) {
        bytes[0U] = static_cast<std::uint8_t>((word >> 24U) & 0xFFU);
        bytes[1U] = static_cast<std::uint8_t>((word >> 16U) & 0xFFU);
        bytes[2U] = static_cast<std::uint8_t>((word >> 8U) & 0xFFU);
        bytes[3U] = static_cast<std::uint8_t>(word & 0xFFU);
        return bytes;
    }
    bytes[0U] = static_cast<std::uint8_t>(word & 0xFFU);
    bytes[1U] = static_cast<std::uint8_t>((word >> 8U) & 0xFFU);
    bytes[2U] = static_cast<std::uint8_t>((word >> 16U) & 0xFFU);
    bytes[3U] = static_cast<std::uint8_t>((word >> 24U) & 0xFFU);
    return bytes;
}

libuasset::ValueResult<std::vector<std::uint8_t>>
libuasset::asset_wire::encode_expression_input_prefix(bool byte_swapped,
                                                      const ExpressionInputWriteDesc& desc,
                                                      const char* section) {
    if (!desc.material_input && (desc.use_constant || !desc.opaque_tail.empty())) {
        return invalid("Non-material expression input forbids UseConstant and tail", section);
    }
    if (desc.material_input && desc.opaque_tail.size() > GMaxExpressionInputTailBytes) {
        return invalid("Expression input opaque tail is missing or oversized", section);
    }
    BinaryWriter writer(byte_swapped);
    writer.write_i32(desc.expression_ref);
    writer.write_i32(desc.output_index);
    if (desc.pins_store_fname) {
        writer.write_name_ref(desc.input_name);
    }
    for (std::int32_t mask : desc.masks) {
        writer.write_i32(mask);
    }
    if (desc.material_input) {
        writer.write_bool32(desc.use_constant);
        if (!desc.opaque_tail.empty()) {
            writer.write_bytes(desc.opaque_tail);
        }
    }
    return writer.take_bytes();
}

libuasset::asset_wire::SoundWaveFlagsInfo
libuasset::asset_wire::classify_sound_wave_flags(std::uint32_t flags) noexcept {
    constexpr std::uint32_t GCookedFlag = 0x1U;
    constexpr std::uint32_t GOwnerLoadingFlag = 0x2U;
    constexpr unsigned GLoadingShift = 2U;
    constexpr std::uint32_t GLoadingMask = 0x7U;
    constexpr std::uint32_t GKnownMask =
        GCookedFlag | GOwnerLoadingFlag | (GLoadingMask << GLoadingShift);
    SoundWaveFlagsInfo info;
    info.flags = flags;
    info.unknown_flags = flags & ~GKnownMask;
    info.has_unknown_flags = info.unknown_flags != 0U;
    info.is_cooked = (flags & GCookedFlag) != 0U;
    info.has_owner_loading_behavior = (flags & GOwnerLoadingFlag) != 0U;
    info.loading_behavior = static_cast<std::uint8_t>((flags >> GLoadingShift) & GLoadingMask);
    return info;
}

libuasset::ValueResult<libuasset::asset_wire::MaterialInterfacePrefix>
libuasset::asset_wire::decode_material_interface_prefix(bool byte_swapped,
                                                        std::span<const std::uint8_t> bytes,
                                                        bool has_saved_cached_data_gate,
                                                        const char* section) {
    MaterialInterfacePrefix result;
    if (!has_saved_cached_data_gate) {
        return result;
    }
    BinaryReader reader(bytes, byte_swapped);
    bool saved = false;
    const Status status = reader.read_bool32(saved);
    if (!status) {
        return malformed("bSavedCachedExpressionData is truncated or invalid", section);
    }
    result.has_saved_cached_expression_data = saved;
    result.opaque_tail_offset = reader.position();
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

libuasset::ValueResult<libuasset::asset_wire::StaticMeshPrefix>
libuasset::asset_wire::decode_static_mesh_header_prefix(bool byte_swapped,
                                                        std::span<const std::uint8_t> bytes,
                                                        const char* section) {
    BinaryReader reader(bytes, byte_swapped);
    StaticMeshPrefix result;
    Status status = reader.read_u8(result.global_strip_flags);
    status = status ? reader.read_u8(result.class_strip_flags) : status;
    if (!status) {
        return malformed("StaticMesh strip flags are truncated", section);
    }
    classify_strip_flags(result.global_strip_flags, result.editor_only_strip_flag,
                         result.audio_visual_strip_flag, result.needed_for_cooking_strip_flag,
                         result.unknown_global_bits, result.has_unknown_global_bits);
    bool cooked = false;
    if (!reader.read_bool32(cooked)) {
        return malformed("StaticMesh bCooked is truncated or invalid", section);
    }
    result.b_cooked = cooked;
    result.opaque_tail_offset = reader.position();
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

libuasset::ValueResult<libuasset::asset_wire::StaticMeshPrefix>
libuasset::asset_wire::decode_static_mesh_prefix(bool byte_swapped,
                                                 std::span<const std::uint8_t> bytes,
                                                 bool has_nav_collision_ref, const char* section) {
    ValueResult<StaticMeshPrefix> header =
        decode_static_mesh_header_prefix(byte_swapped, bytes, section);
    if (!header) {
        return std::unexpected(header.error());
    }
    StaticMeshPrefix result = *header;
    BinaryReader reader(bytes.subspan(result.consumed), byte_swapped);
    if (!reader.read_i32(result.body_setup_ref)) {
        return malformed("StaticMesh BodySetup reference is truncated", section);
    }
    if (has_nav_collision_ref) {
        if (!reader.read_i32(result.nav_collision_ref)) {
            return malformed("StaticMesh NavCollision reference is truncated", section);
        }
        result.has_nav_collision_ref = true;
    }
    Guid lighting_guid;
    if (!reader.read_guid(lighting_guid)) {
        return malformed("StaticMesh LightingGuid is truncated", section);
    }
    result.lighting_guid_words[0] = lighting_guid.a;
    result.lighting_guid_words[1] = lighting_guid.b;
    result.lighting_guid_words[2] = lighting_guid.c;
    result.lighting_guid_words[3] = lighting_guid.d;
    result.opaque_tail_offset = result.consumed + reader.position();
    result.consumed = static_cast<std::size_t>(result.opaque_tail_offset);
    return result;
}

libuasset::ValueResult<bool> libuasset::asset_wire::decode_anim_sequence_compressed_flag(
    bool byte_swapped, std::span<const std::uint8_t> bytes, const char* section) {
    BinaryReader reader(bytes, byte_swapped);
    bool compressed = false;
    if (!reader.read_bool32(compressed)) {
        return malformed("AnimSequence bSerializeCompressedData is truncated or invalid", section);
    }
    return compressed;
}

libuasset::ValueResult<libuasset::asset_wire::SoundWavePrefix>
libuasset::asset_wire::decode_sound_wave_prefix(bool byte_swapped,
                                                std::span<const std::uint8_t> bytes,
                                                bool has_legacy_compression_name,
                                                const char* section) {
    BinaryReader reader(bytes, byte_swapped);
    SoundWavePrefix result;
    std::uint32_t flags = 0U;
    if (!reader.read_u32(flags)) {
        return malformed("SoundWave Flags is truncated", section);
    }
    result.flags = classify_sound_wave_flags(flags);
    if (has_legacy_compression_name) {
        if (!reader.read_name_ref(result.legacy_compression_name)) {
            return malformed("Legacy SoundWave compression name is truncated", section);
        }
        result.has_legacy_compression_name = true;
    }
    result.opaque_tail_offset = reader.position();
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

libuasset::ValueResult<libuasset::asset_wire::SoundCuePrefix>
libuasset::asset_wire::decode_sound_cue_prefix(bool byte_swapped,
                                               std::span<const std::uint8_t> bytes,
                                               bool has_strip_and_graph, const char* section) {
    SoundCuePrefix result;
    if (!has_strip_and_graph) {
        return result;
    }
    BinaryReader reader(bytes, byte_swapped);
    Status status = reader.read_u8(result.global_strip_flags);
    status = status ? reader.read_u8(result.class_strip_flags) : status;
    if (!status) {
        return malformed("SoundCue strip flags are truncated", section);
    }
    classify_strip_flags(result.global_strip_flags, result.editor_only_strip_flag,
                         result.audio_visual_strip_flag, result.needed_for_cooking_strip_flag,
                         result.unknown_global_bits, result.has_unknown_global_bits);
    if (!reader.read_i32(result.sound_cue_graph_ref)) {
        return malformed("SoundCueGraph reference is truncated", section);
    }
    result.has_strip_and_graph = true;
    result.opaque_tail_offset = reader.position();
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

libuasset::ValueResult<libuasset::asset_wire::SoundWaveNativeTail>
libuasset::asset_wire::decode_sound_wave_native_tail(bool byte_swapped,
                                                     std::span<const std::uint8_t> bytes,
                                                     bool has_legacy_compression_name,
                                                     const char* section) {
    BinaryReader reader(bytes, byte_swapped);
    SoundWaveNativeTail result;
    std::uint32_t flags = 0U;
    const Status status = reader.read_u32(flags);
    if (!status) {
        return malformed("USoundWave Flags is truncated", section);
    }
    result.flags = classify_sound_wave_flags(flags);
    if (has_legacy_compression_name) {
        if (!reader.read_name_ref(result.legacy_compression_name)) {
            return malformed("USoundWave legacy compression FName is truncated", section);
        }
        result.has_legacy_compression_name = true;
    }
    const std::uint64_t cue_points_offset = reader.position();
    const std::uint64_t input_size = static_cast<std::uint64_t>(bytes.size());
    if (input_size < cue_points_offset || input_size - cue_points_offset < GGuidSize) {
        return malformed("USoundWave native tail is shorter than CompressedDataGuid", section);
    }
    const std::uint64_t guid_offset = input_size - GGuidSize;
    const Status seek_status = reader.seek(guid_offset);
    if (!seek_status) {
        return std::unexpected(seek_status.error());
    }
    Guid guid;
    if (!reader.read_guid(guid)) {
        return malformed("USoundWave CompressedDataGuid is truncated", section);
    }
    result.cue_points_offset = cue_points_offset;
    result.opaque_payload_size = guid_offset - cue_points_offset;
    result.has_opaque_payload = result.opaque_payload_size != 0U;
    result.compressed_data_guid_offset = guid_offset;
    result.compressed_data_guid = guid;
    return result;
}

libuasset::ValueResult<std::vector<std::uint8_t>>
libuasset::asset_wire::encode_sound_wave_native_tail(bool byte_swapped,
                                                     const SoundWaveNativeWriteDesc& desc,
                                                     const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    writer.write_u32(desc.flags);
    if (desc.has_legacy_compression_name) {
        writer.write_name_ref(desc.legacy_compression_name);
    }
    if (!desc.opaque_payload.empty()) {
        writer.write_bytes(desc.opaque_payload);
    }
    const Guid guid{desc.compressed_data_guid_words[0], desc.compressed_data_guid_words[1],
                    desc.compressed_data_guid_words[2], desc.compressed_data_guid_words[3]};
    writer.write_guid(guid);
    return writer.take_bytes();
}

libuasset::ValueResult<std::vector<std::uint8_t>>
libuasset::asset_wire::encode_sound_cue_native_tail(bool byte_swapped,
                                                    const SoundCueNativeWriteDesc& desc,
                                                    const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    if (desc.has_strip_and_graph_gate) {
        writer.write_u8(desc.global_strip_flags);
        writer.write_u8(desc.class_strip_flags);
        writer.write_i32(desc.sound_cue_graph_ref);
    }
    if (!desc.opaque_tail.empty()) {
        writer.write_bytes(desc.opaque_tail);
    }
    return writer.take_bytes();
}

libuasset::ValueResult<std::vector<std::uint8_t>>
libuasset::asset_wire::encode_static_mesh_native_tail(bool byte_swapped,
                                                      const StaticMeshNativeWriteDesc& desc,
                                                      const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    writer.write_u8(desc.global_strip_flags);
    writer.write_u8(desc.class_strip_flags);
    writer.write_bool32(false); /* uncooked: bCooked = false */
    writer.write_i32(desc.body_setup_ref);
    if (desc.has_nav_collision_ref) {
        writer.write_i32(desc.nav_collision_ref);
    }
    const Guid guid{desc.lighting_guid_words[0], desc.lighting_guid_words[1],
                    desc.lighting_guid_words[2], desc.lighting_guid_words[3]};
    writer.write_guid(guid);
    if (!desc.opaque_tail.empty()) {
        writer.write_bytes(desc.opaque_tail);
    }
    return writer.take_bytes();
}
