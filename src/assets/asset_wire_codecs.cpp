// SPDX-License-Identifier: MPL-2.0

#include "assets/asset_wire_codecs.h"

#include "assets/audio_umg_input_conformance.h"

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
#include "format/serialization_archive.h"

namespace {

using libuasset::bounded_limit;
using libuasset::ErrorCategory;
using libuasset::LoadArchive;
using libuasset::ParseLimits;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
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

/** Builds the file-version-only context carrying caller limits for wire-only codecs. */
SerializationContext wire_context(const ParseLimits& limits = ParseLimits{}) {
    return SerializationContext(libuasset::PackageFileVersion{}, limits);
}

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

/** Parses an FString through the archive and reports the consumed wire bytes. */
ValueResult<std::string> read_fstring_utf8(LoadArchive& archive, std::size_t& out_consumed) {
    libuasset::FString json;
    const libuasset::Status status = archive.fstring(json);
    if (!status) {
        return std::unexpected(status.error());
    }
    out_consumed = static_cast<std::size_t>(archive.position());
    return json.to_utf8();
}

/** Validates that one resource block fits the signed length wire field. */
ValueResult<bool> validate_resource_block(std::span<const std::uint8_t> block,
                                          const char* section) {
    if (block.size() > static_cast<std::size_t>(GMaxResourceLength)) {
        return invalid("Shader map resource block is missing or oversized", section);
    }
    return true;
}

/** Transfers the two FStripDataFlags bytes in declaration order. */
template <typename Archive>
libuasset::Status transfer_strip_flag_pair(Archive& archive, std::uint8_t& global_flags,
                                           std::uint8_t& class_flags) {
    libuasset::Status status = archive.u8(global_flags);
    return status ? archive.u8(class_flags) : status;
}

/** Transfers one optional legacy compression FName guarded by has_name. */
template <typename Archive>
libuasset::Status transfer_legacy_name(Archive& archive, bool has_name, libuasset::NameRef& name) {
    if (!has_name) {
        return {};
    }
    return archive.name_ref(name);
}

/** Order-preserving USoundWave flags/name transfer with per-field failure step. */
template <typename Archive> struct SoundWaveFlagsTransfer {
    libuasset::Status status;
    std::size_t failing_field = 0U; /* 0 Flags, 1 legacy compression FName */
};

/** Transfers the USoundWave Flags word plus the optional legacy compression FName. */
template <typename Archive>
SoundWaveFlagsTransfer<Archive> transfer_sound_wave_flags(Archive& archive, std::uint32_t& flags,
                                                          bool has_name, libuasset::NameRef& name) {
    SoundWaveFlagsTransfer<Archive> transfer;
    transfer.status = archive.u32(flags);
    if (!transfer.status) {
        transfer.failing_field = 0U;
        return transfer;
    }
    if (has_name) {
        transfer.status = archive.name_ref(name);
        if (!transfer.status) {
            transfer.failing_field = 1U;
            return transfer;
        }
    }
    return transfer;
}

/** Order-preserving expression-input core transfer with per-field failure step. */
template <typename Archive> struct ExpressionInputCoreTransfer {
    libuasset::Status status;
    std::size_t failing_field = 0U; /* 0 ref, 1 output index, 2 name, 3 mask */
};

/** Transfers the expression-input scalar/name/mask core in declaration order. */
template <typename Archive>
ExpressionInputCoreTransfer<Archive>
transfer_expression_input_core(Archive& archive, std::int32_t& expression_ref,
                               std::int32_t& output_index, bool pins_store_fname,
                               libuasset::NameRef& input_name, std::array<std::int32_t, 5>& masks) {
    ExpressionInputCoreTransfer<Archive> transfer;
    transfer.status = archive.i32(expression_ref);
    if (!transfer.status) {
        transfer.failing_field = 0U;
        return transfer;
    }
    transfer.status = archive.i32(output_index);
    if (!transfer.status) {
        transfer.failing_field = 1U;
        return transfer;
    }
    if (pins_store_fname) {
        transfer.status = archive.name_ref(input_name);
        if (!transfer.status) {
            transfer.failing_field = 2U;
            return transfer;
        }
    }
    for (std::int32_t& mask : masks) {
        transfer.status = archive.i32(mask);
        if (!transfer.status) {
            transfer.failing_field = 3U;
            return transfer;
        }
    }
    return transfer;
}

/** Order-preserving static-mesh body transfer with per-field failure step. */
template <typename Archive> struct StaticMeshBodyTransfer {
    libuasset::Status status;
    std::size_t failing_field = 0U; /* 0 BodySetup, 1 NavCollision, 2 LightingGuid */
};

/** Transfers the static-mesh body refs and lighting GUID in declaration order. */
template <typename Archive>
StaticMeshBodyTransfer<Archive>
transfer_static_mesh_body(Archive& archive, std::int32_t& body_setup_ref,
                          bool has_nav_collision_ref, std::int32_t& nav_collision_ref,
                          libuasset::Guid& lighting_guid) {
    StaticMeshBodyTransfer<Archive> transfer;
    transfer.status = archive.i32(body_setup_ref);
    if (!transfer.status) {
        transfer.failing_field = 0U;
        return transfer;
    }
    if (has_nav_collision_ref) {
        transfer.status = archive.i32(nav_collision_ref);
        if (!transfer.status) {
            transfer.failing_field = 1U;
            return transfer;
        }
    }
    transfer.status = archive.guid(lighting_guid);
    if (!transfer.status) {
        transfer.failing_field = 2U;
        return transfer;
    }
    return transfer;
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
    libuasset::BinaryReader reader(bytes, byte_swapped);
    LoadArchive archive(reader, wire_context());
    const ValueResult<std::string> text = read_fstring_utf8(archive, out_consumed);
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
    LoadArchive archive(reader, wire_context(limits));
    const std::size_t max_entries = bounded_limit(effective_max_entries(limits), GMaxListEntries);
    std::int32_t count = 0;
    const Status count_status = archive.i32(count);
    if (!count_status || count < 0 || static_cast<std::uint32_t>(count) > max_entries) {
        return malformed("Shader map resource count is invalid", section);
    }
    if (static_cast<std::uint64_t>(count) > archive.remaining() / GMinShaderMapEntryBytes) {
        return malformed("Shader map resource count exceeds remaining bytes", section);
    }
    ShaderMapsDecodeResult result;
    result.block_count = static_cast<std::uint32_t>(count);
    for (std::int32_t index = 0; index < count; ++index) {
        std::int32_t byte_length = 0;
        const Status length_status = archive.i32(byte_length);
        if (!length_status || byte_length < 0) {
            return malformed("Shader map resource length is invalid", section);
        }
        const std::uint64_t offset = archive.position();
        const std::uint64_t length = static_cast<std::uint64_t>(byte_length);
        if (length > archive.remaining()) {
            return malformed("Shader map resource bytes are truncated", section);
        }
        const Status skip_status = archive.skip(length);
        if (!skip_status) {
            return malformed("Shader map resource bytes are truncated", section);
        }
        OpaqueRange range;
        range.offset = offset;
        range.size = length;
        result.blocks.push_back(range);
    }
    result.consumed = archive.position();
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
    SaveArchive archive(writer, wire_context(limits));
    const Status count_status = archive.i32(static_cast<std::int32_t>(blocks.size()));
    if (!count_status) {
        return invalid("Shader map resource count exceeds configured limits", section);
    }
    for (std::span<const std::uint8_t> block : blocks) {
        const Status length_status = archive.i32(static_cast<std::int32_t>(block.size()));
        if (!length_status) {
            return std::unexpected(length_status.error());
        }
        if (!block.empty()) {
            const Status bytes_status = archive.bytes(block);
            if (!bytes_status) {
                return std::unexpected(bytes_status.error());
            }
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
    LoadArchive archive(reader, wire_context());
    ExpressionInputPrefix result;
    const ExpressionInputCoreTransfer<LoadArchive> core =
        transfer_expression_input_core(archive, result.expression_ref, result.output_index,
                                       pins_store_fname, result.input_name, result.masks);
    if (!core.status) {
        switch (core.failing_field) {
        case 0U:
            return malformed("ExpressionInput reference is truncated", section);
        case 1U:
            return malformed("ExpressionInput OutputIndex is truncated", section);
        case 2U:
            return malformed("ExpressionInput InputName is truncated", section);
        default:
            return malformed("ExpressionInput mask field is truncated", section);
        }
    }
    result.has_input_name = pins_store_fname;
    if (material_input) {
        bool use_constant = false;
        if (!archive.bool32(use_constant)) {
            return malformed("ExpressionInput UseConstant bool is truncated or invalid", section);
        }
        result.has_use_constant = true;
        result.use_constant = use_constant;
    }
    result.opaque_tail_offset = archive.position();
    result.consumed = static_cast<std::size_t>(archive.position());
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
    SaveArchive archive(writer, wire_context());
    std::int32_t expression_ref = desc.expression_ref;
    std::int32_t output_index = desc.output_index;
    NameRef input_name = desc.input_name;
    std::array<std::int32_t, 5> masks = desc.masks;
    const ExpressionInputCoreTransfer<SaveArchive> core = transfer_expression_input_core(
        archive, expression_ref, output_index, desc.pins_store_fname, input_name, masks);
    if (!core.status) {
        return std::unexpected(core.status.error());
    }
    if (desc.material_input) {
        const Status bool_status = archive.bool32(desc.use_constant);
        if (!bool_status) {
            return std::unexpected(bool_status.error());
        }
        if (!desc.opaque_tail.empty()) {
            const Status tail_status = archive.bytes(desc.opaque_tail);
            if (!tail_status) {
                return std::unexpected(tail_status.error());
            }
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
    LoadArchive archive(reader, wire_context());
    bool saved = false;
    const Status status = archive.bool32(saved);
    if (!status) {
        return malformed("bSavedCachedExpressionData is truncated or invalid", section);
    }
    result.has_saved_cached_expression_data = saved;
    result.opaque_tail_offset = archive.position();
    result.consumed = static_cast<std::size_t>(archive.position());
    return result;
}

libuasset::ValueResult<libuasset::asset_wire::StaticMeshPrefix>
libuasset::asset_wire::decode_static_mesh_header_prefix(bool byte_swapped,
                                                        std::span<const std::uint8_t> bytes,
                                                        const char* section) {
    BinaryReader reader(bytes, byte_swapped);
    LoadArchive archive(reader, wire_context());
    StaticMeshPrefix result;
    const Status flags_status =
        transfer_strip_flag_pair(archive, result.global_strip_flags, result.class_strip_flags);
    if (!flags_status) {
        return malformed("StaticMesh strip flags are truncated", section);
    }
    classify_strip_flags(result.global_strip_flags, result.editor_only_strip_flag,
                         result.audio_visual_strip_flag, result.needed_for_cooking_strip_flag,
                         result.unknown_global_bits, result.has_unknown_global_bits);
    bool cooked = false;
    if (!archive.bool32(cooked)) {
        return malformed("StaticMesh bCooked is truncated or invalid", section);
    }
    result.b_cooked = cooked;
    result.opaque_tail_offset = archive.position();
    result.consumed = static_cast<std::size_t>(archive.position());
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
    LoadArchive archive(reader, wire_context());
    Guid lighting_guid;
    const StaticMeshBodyTransfer<LoadArchive> body =
        transfer_static_mesh_body(archive, result.body_setup_ref, has_nav_collision_ref,
                                  result.nav_collision_ref, lighting_guid);
    if (!body.status) {
        switch (body.failing_field) {
        case 0U:
            return malformed("StaticMesh BodySetup reference is truncated", section);
        case 1U:
            return malformed("StaticMesh NavCollision reference is truncated", section);
        default:
            return malformed("StaticMesh LightingGuid is truncated", section);
        }
    }
    result.has_nav_collision_ref = has_nav_collision_ref;
    result.lighting_guid_words[0] = lighting_guid.a;
    result.lighting_guid_words[1] = lighting_guid.b;
    result.lighting_guid_words[2] = lighting_guid.c;
    result.lighting_guid_words[3] = lighting_guid.d;
    result.opaque_tail_offset = result.consumed + archive.position();
    result.consumed = static_cast<std::size_t>(result.opaque_tail_offset);
    return result;
}

libuasset::ValueResult<bool> libuasset::asset_wire::decode_anim_sequence_compressed_flag(
    bool byte_swapped, std::span<const std::uint8_t> bytes, const char* section) {
    BinaryReader reader(bytes, byte_swapped);
    LoadArchive archive(reader, wire_context());
    bool compressed = false;
    if (!archive.bool32(compressed)) {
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
    LoadArchive archive(reader, wire_context());
    SoundWavePrefix result;
    std::uint32_t flags = 0U;
    const SoundWaveFlagsTransfer<LoadArchive> wave = transfer_sound_wave_flags(
        archive, flags, has_legacy_compression_name, result.legacy_compression_name);
    if (!wave.status) {
        return malformed(wave.failing_field == 0U
                             ? "SoundWave Flags is truncated"
                             : "Legacy SoundWave compression name is truncated",
                         section);
    }
    result.flags = classify_sound_wave_flags(flags);
    result.has_legacy_compression_name = has_legacy_compression_name;
    result.opaque_tail_offset = archive.position();
    result.consumed = static_cast<std::size_t>(archive.position());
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
    LoadArchive archive(reader, wire_context());
    const Status flags_status =
        transfer_strip_flag_pair(archive, result.global_strip_flags, result.class_strip_flags);
    if (!flags_status) {
        return malformed("SoundCue strip flags are truncated", section);
    }
    classify_strip_flags(result.global_strip_flags, result.editor_only_strip_flag,
                         result.audio_visual_strip_flag, result.needed_for_cooking_strip_flag,
                         result.unknown_global_bits, result.has_unknown_global_bits);
    result.has_strip_flags = true;
    if ((result.global_strip_flags & GStripEditorOnlyBit) == 0U) {
        if (!archive.i32(result.sound_cue_graph_ref)) {
            return malformed("SoundCueGraph reference is truncated", section);
        }
        result.has_sound_cue_graph = true;
        result.has_strip_and_graph = true;
    }
    result.opaque_tail_offset = archive.position();
    result.consumed = static_cast<std::size_t>(archive.position());
    return result;
}

libuasset::ValueResult<libuasset::asset_wire::SoundWaveNativeTail>
libuasset::asset_wire::decode_sound_wave_native_tail(bool byte_swapped,
                                                     std::span<const std::uint8_t> bytes,
                                                     const SoundWaveNativeDecodeOptions& options,
                                                     const char* section) {
    SoundWaveSequenceOptions sequence_options;
    sequence_options.has_legacy_compression_name = options.has_legacy_compression_name;
    sequence_options.serialize_cue_points = options.serialize_cue_points;
    sequence_options.use_editor_bulk_data = options.use_editor_bulk_data;
    sequence_options.streaming_disabled = options.streaming_disabled;
    sequence_options.supports_streaming = options.supports_streaming;
    sequence_options.object_reference_collector = options.object_reference_collector;
    sequence_options.is_streaming_sound = options.is_streaming_sound;
    sequence_options.should_stream_sound = options.should_stream_sound;
    sequence_options.cooking_save = options.cooking_save;
    const ValueResult<SoundWaveSequence> scanned =
        scan_sound_wave_sequence(byte_swapped, bytes, sequence_options, ParseLimits{}, section);
    if (!scanned) {
        return std::unexpected(scanned.error());
    }
    SoundWaveNativeTail result;
    result.flags = scanned->flags;
    result.has_legacy_compression_name = scanned->has_legacy_compression_name;
    result.legacy_compression_name = scanned->legacy_compression_name;
    result.cue_points_offset = scanned->cue_points_offset;
    result.compressed_data_guid_offset = scanned->compressed_data_guid_offset;
    result.opaque_payload_size = scanned->compressed_data_guid_offset - scanned->cue_points_offset;
    result.has_opaque_payload = result.opaque_payload_size != 0U;
    result.compressed_data_guid = scanned->compressed_data_guid;
    result.has_cue_points = scanned->has_cue_points;
    result.cue_point_count = scanned->cue_point_count;
    result.cue_points_size = scanned->cue_points_size;
    result.has_cooked_format_container = scanned->has_cooked_format_container;
    result.format_count = scanned->format_count;
    result.cooked_format_container_size = scanned->cooked_format_container_size;
    result.has_raw_payload = scanned->has_raw_payload;
    result.raw_payload_offset = scanned->raw_payload_offset;
    result.raw_payload_size = scanned->raw_payload_size;
    result.has_streamed_platform_data = scanned->has_streamed_platform_data;
    result.streamed_chunk_count = scanned->streamed_chunk_count;
    result.streamed_platform_data_offset = scanned->streamed_platform_data_offset;
    result.streamed_platform_data_size = scanned->streamed_platform_data_size;
    result.consumed = scanned->consumed;
    return result;
}

libuasset::ValueResult<libuasset::asset_wire::SoundWaveNativeTail>
libuasset::asset_wire::decode_sound_wave_native_tail(bool byte_swapped,
                                                     std::span<const std::uint8_t> bytes,
                                                     bool has_legacy_compression_name,
                                                     const char* section) {
    const ValueResult<SoundWavePrefix> prefix =
        decode_sound_wave_prefix(byte_swapped, bytes, has_legacy_compression_name, section);
    if (!prefix) {
        return std::unexpected(prefix.error());
    }
    SoundWaveNativeDecodeOptions options;
    options.has_legacy_compression_name = has_legacy_compression_name;
    options.serialize_cue_points = prefix->flags.is_cooked;
    options.use_editor_bulk_data = false;
    options.streaming_disabled = true;
    options.supports_streaming = false;
    return decode_sound_wave_native_tail(byte_swapped, bytes, options, section);
}

libuasset::ValueResult<std::vector<std::uint8_t>>
libuasset::asset_wire::encode_sound_wave_native_tail(bool byte_swapped,
                                                     const SoundWaveNativeWriteDesc& desc,
                                                     const char* section) {
    if ((desc.flags & 0x1U) != 0U) {
        return invalid("Cooked USoundWave native tail is outside uncooked encode scope", section);
    }
    const ValueResult<SoundWaveRawEditorPayload> parsed = decode_sound_wave_raw_editor_payload(
        byte_swapped, desc.opaque_payload, desc.use_editor_bulk_data, ParseLimits{}, section);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed != desc.opaque_payload.size()) {
        return malformed("USoundWave raw payload has trailing bytes", section);
    }
    SoundWaveRawEditorPayloadWrite raw;
    raw.is_editor_bulk_data = parsed->is_editor_bulk_data;
    raw.legacy_bulk = parsed->legacy_bulk;
    raw.editor_bulk = parsed->editor_bulk;
    raw.has_editor_offset_in_file = parsed->editor_bulk.has_offset_in_file;
    raw.editor_offset_in_file = parsed->editor_bulk.offset_in_file;
    if (parsed->has_inline_legacy_payload) {
        raw.inline_legacy_payload = desc.opaque_payload.subspan(
            static_cast<std::size_t>(parsed->inline_legacy_payload_offset),
            static_cast<std::size_t>(parsed->inline_legacy_payload_size));
    }
    if (parsed->opaque_payload_size != 0U) {
        raw.opaque_payload =
            desc.opaque_payload.subspan(static_cast<std::size_t>(parsed->opaque_payload_offset),
                                        static_cast<std::size_t>(parsed->opaque_payload_size));
    }
    SoundWaveSequenceWrite sequence;
    sequence.flags = desc.flags;
    sequence.has_legacy_compression_name = desc.has_legacy_compression_name;
    sequence.legacy_compression_name = desc.legacy_compression_name;
    sequence.has_raw_payload = true;
    sequence.raw_payload = raw;
    sequence.compressed_data_guid =
        Guid{desc.compressed_data_guid_words[0], desc.compressed_data_guid_words[1],
             desc.compressed_data_guid_words[2], desc.compressed_data_guid_words[3]};
    SoundWaveSequenceOptions options;
    options.has_legacy_compression_name = desc.has_legacy_compression_name;
    options.use_editor_bulk_data = desc.use_editor_bulk_data;
    options.streaming_disabled = true;
    options.supports_streaming = false;
    return encode_sound_wave_sequence(byte_swapped, sequence, options, ParseLimits{}, section);
}

libuasset::ValueResult<std::vector<std::uint8_t>>
libuasset::asset_wire::encode_sound_cue_native_tail(bool byte_swapped,
                                                    const SoundCueNativeWriteDesc& desc,
                                                    const char* section) {
    if (!desc.has_strip_and_graph_gate && desc.sound_cue_graph_ref != 0) {
        return invalid("SoundCueGraph reference supplied while the gate is clear", section);
    }
    BinaryWriter writer(byte_swapped);
    SaveArchive archive(writer, wire_context());
    if (desc.has_strip_and_graph_gate) {
        std::uint8_t global_flags = desc.global_strip_flags;
        std::uint8_t class_flags = desc.class_strip_flags;
        const Status flags_status = transfer_strip_flag_pair(archive, global_flags, class_flags);
        if (!flags_status) {
            return std::unexpected(flags_status.error());
        }
        if ((desc.global_strip_flags & GStripEditorOnlyBit) == 0U) {
            const Status graph_status = archive.i32(desc.sound_cue_graph_ref);
            if (!graph_status) {
                return std::unexpected(graph_status.error());
            }
        } else if (desc.sound_cue_graph_ref != 0) {
            return invalid("SoundCueGraph reference supplied for editor-only stripped SoundCue",
                           section);
        }
    }
    if (!desc.opaque_tail.empty()) {
        const Status status = archive.bytes(desc.opaque_tail);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    return writer.take_bytes();
}

libuasset::ValueResult<std::vector<std::uint8_t>>
libuasset::asset_wire::encode_static_mesh_native_tail(bool byte_swapped,
                                                      const StaticMeshNativeWriteDesc& desc,
                                                      const char* section) {
    (void)section;
    BinaryWriter writer(byte_swapped);
    SaveArchive archive(writer, wire_context());
    std::uint8_t global_flags = desc.global_strip_flags;
    std::uint8_t class_flags = desc.class_strip_flags;
    Status status = transfer_strip_flag_pair(archive, global_flags, class_flags);
    status = status ? archive.bool32(false) : status; /* uncooked: bCooked = false */
    if (!status) {
        return std::unexpected(status.error());
    }
    std::int32_t body_setup_ref = desc.body_setup_ref;
    std::int32_t nav_collision_ref = desc.nav_collision_ref;
    Guid lighting_guid{desc.lighting_guid_words[0], desc.lighting_guid_words[1],
                       desc.lighting_guid_words[2], desc.lighting_guid_words[3]};
    const StaticMeshBodyTransfer<SaveArchive> body = transfer_static_mesh_body(
        archive, body_setup_ref, desc.has_nav_collision_ref, nav_collision_ref, lighting_guid);
    if (!body.status) {
        return std::unexpected(body.status.error());
    }
    if (!desc.opaque_tail.empty()) {
        status = archive.bytes(desc.opaque_tail);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    return writer.take_bytes();
}
