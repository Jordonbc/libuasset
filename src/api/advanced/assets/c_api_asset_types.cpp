#include <libuasset/advanced/assets/asset_types.h>

#include <array>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "asset-types";
constexpr const char* GDataTableClassPath = "/Script/Engine.DataTable";
constexpr std::size_t GExpressionMaskCount = 5U;
constexpr std::uint32_t GMaxListEntries = 1U << 20;
constexpr std::uint64_t GMinShaderMapEntryBytes = 4U;
constexpr std::uint32_t GSoundFlagCooked = 0x1U;
constexpr std::uint32_t GSoundFlagOwnerLoading = 0x2U;
constexpr unsigned GSoundLoadingShift = 2U;
constexpr std::uint32_t GSoundLoadingMask = 0x7U;
constexpr std::uint32_t GSoundKnownFlagsMask =
    GSoundFlagCooked | GSoundFlagOwnerLoading | (GSoundLoadingMask << GSoundLoadingShift);
constexpr std::uint8_t GStripDocumentedGlobalMask = 0x07U;
constexpr std::uint8_t GStripEditorOnlyBit = 0x01U;
constexpr std::uint8_t GStripAudioVisualBit = 0x02U;
constexpr std::uint8_t GStripNeededForCookingBit = 0x04U;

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

/** Asset class descriptor row. */
struct AssetClassRow {
    const char* path;
    std::uint32_t family;
    bool tagged;
    bool native_prefix;
    bool opaque_block;
    bool requires_schema;
    bool reject_cooked;
};

constexpr std::array<AssetClassRow, 40> GAssetClasses = {{
    {"/Script/Engine.DataAsset", UASSET_ASSET_FAMILY_DATA_ASSET, true, false, false, false, false},
    {"/Script/Engine.PrimaryDataAsset", UASSET_ASSET_FAMILY_PRIMARY_DATA_ASSET, true, false, false,
     false, false},
    {"/Script/Engine.DataTable", UASSET_ASSET_FAMILY_DATA_TABLE, true, true, true, true, false},
    {"/Script/Engine.MaterialInterface", UASSET_ASSET_FAMILY_MATERIAL_INTERFACE, true, true, true,
     false, false},
    {"/Script/Engine.Material", UASSET_ASSET_FAMILY_MATERIAL, true, true, true, false, false},
    {"/Script/Engine.MaterialFunction", UASSET_ASSET_FAMILY_MATERIAL_FUNCTION, true, true, true, false,
     false},
    {"/Script/Engine.MaterialInstance", UASSET_ASSET_FAMILY_MATERIAL_INSTANCE, true, true, true, false,
     false},
    {"/Script/Engine.MaterialInstanceConstant", UASSET_ASSET_FAMILY_MATERIAL_INSTANCE, true, true, true,
     false, false},
    {"/Script/Engine.MaterialExpression", UASSET_ASSET_FAMILY_MATERIAL_EXPRESSION, true, false, false,
     false, false},
    {"/Script/Engine.AssetUserData", UASSET_ASSET_FAMILY_ASSET_USER_DATA, true, false, false, false,
     false},
    {"/Script/Engine.AssetImportData", UASSET_ASSET_FAMILY_ASSET_IMPORT_DATA, true, true, false, false,
     false},
    {"/Script/Engine.Texture", UASSET_ASSET_FAMILY_TEXTURE, true, true, false, false, true},
    {"/Script/Engine.Texture2D", UASSET_ASSET_FAMILY_TEXTURE2D, true, true, true, false, true},
    {"/Script/Engine.StaticMesh", UASSET_ASSET_FAMILY_STATIC_MESH, true, true, true, false, true},
    {"/Script/Engine.Skeleton", UASSET_ASSET_FAMILY_SKELETON, true, true, true, false, false},
    {"/Script/Engine.SkeletalMesh", UASSET_ASSET_FAMILY_SKELETAL_MESH, true, true, true, false, true},
    {"/Script/Engine.AnimSequenceBase", UASSET_ASSET_FAMILY_ANIM_SEQUENCE_BASE, true, true, true, false,
     false},
    {"/Script/Engine.AnimSequence", UASSET_ASSET_FAMILY_ANIM_SEQUENCE, true, true, true, false, false},
    {"/Script/Engine.SoundWave", UASSET_ASSET_FAMILY_SOUND_WAVE, true, true, true, false, true},
    {"/Script/Engine.SoundCue", UASSET_ASSET_FAMILY_SOUND_CUE, true, true, false, false, false},
    {"/Script/Engine.SoundBase", UASSET_ASSET_FAMILY_SOUND_BASE, true, false, false, false, false},
    {"/Script/UMG.WidgetBlueprintGeneratedClass", UASSET_ASSET_FAMILY_WIDGET_BG_CLASS, true, true, true,
     false, false},
    {"/Script/UMG.WidgetTree", UASSET_ASSET_FAMILY_WIDGET_TREE, true, false, false, false, false},
    {"/Script/UMG.UserWidget", UASSET_ASSET_FAMILY_USER_WIDGET, true, false, false, false, false},
    {"/Script/AIModule.BehaviorTree", UASSET_ASSET_FAMILY_BEHAVIOR_TREE, true, false, false, false,
     false},
    {"/Script/AIModule.BlackboardData", UASSET_ASSET_FAMILY_BLACKBOARD_DATA, true, false, false, false,
     false},
    {"/Script/EnhancedInput.InputMappingContext", UASSET_ASSET_FAMILY_INPUT_MAPPING_CONTEXT, true,
     false, true, false, false},
    {"/Script/EnhancedInput.InputAction", UASSET_ASSET_FAMILY_INPUT_ACTION, true, false, false, false,
     false},
    {"/Script/Engine.World", UASSET_ASSET_FAMILY_WORLD, true, true, true, false, false},
    {"/Script/Engine.Level", UASSET_ASSET_FAMILY_LEVEL, true, true, true, false, false},
    {"/Script/Engine.WorldPartition", UASSET_ASSET_FAMILY_WORLD_PARTITION, true, true, false, false,
     false},
    {"/Script/Engine.Actor", UASSET_ASSET_FAMILY_ACTOR, true, true, false, false, false},
    {"/Script/Engine.ActorComponent", UASSET_ASSET_FAMILY_ACTOR_COMPONENT, true, true, false, false,
     false},
    {"/Script/Engine.LevelInstance", UASSET_ASSET_FAMILY_LEVEL_INSTANCE, true, true, false, false,
     false},
    {"/Script/Engine.WorldDataLayers", UASSET_ASSET_FAMILY_WORLD_DATA_LAYERS, true, true, false, false,
     false},
    {"/Script/Engine.DataLayerInstance", UASSET_ASSET_FAMILY_DATA_LAYER_INSTANCE, true, true, false,
     false, false},
    {"/Script/Engine.WorldSettings", UASSET_ASSET_FAMILY_WORLD_SETTINGS, true, true, false, false,
     false},
    {"/Script/Engine.WorldComposition", UASSET_ASSET_FAMILY_WORLD_COMPOSITION, true, true, true, false,
     false},
    {"/Script/LevelSequence.LevelSequence", UASSET_ASSET_FAMILY_LEVEL_SEQUENCE, true, true, true, false,
     false},
    {"/Script/ControlRig.ControlRig", UASSET_ASSET_FAMILY_CONTROL_RIG, true, true, true, false, false},
}};

/** Finds a class row by exact path. */
const AssetClassRow* find_class_row(std::string_view path) noexcept {
    for (const AssetClassRow& row : GAssetClasses) {
        if (path == row.path) {
            return &row;
        }
    }
    return nullptr;
}

} // namespace

uasset_status uasset_asset_classify_class_path(const char* class_path, uasset_asset_class_info* out,
                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (class_path == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Class path and output are required", GSection);
            }
            uasset_asset_class_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            const AssetClassRow* row = find_class_row(class_path);
            if (row == nullptr) {
                if (std::string_view(class_path).find("Niagara") != std::string_view::npos) {
                    result.family = UASSET_ASSET_FAMILY_NIAGARA;
                    result.has_tagged_properties = 1U;
                    result.has_opaque_native_block = 1U;
                } else {
                    result.family = UASSET_ASSET_FAMILY_UNKNOWN;
                }
            } else {
                result.family = row->family;
                result.has_tagged_properties = row->tagged ? 1U : 0U;
                result.has_native_prefix = row->native_prefix ? 1U : 0U;
                result.has_opaque_native_block = row->opaque_block ? 1U : 0U;
                result.requires_schema = row->requires_schema ? 1U : 0U;
                result.reject_if_cooked = row->reject_cooked ? 1U : 0U;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected asset class classification failure");
}

uasset_status uasset_asset_import_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                      uint8_t has_json_blob, uasset_string* out_json,
                                      size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_json == nullptr || out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            if (has_json_blob == 0U) {
                const uasset_status string_status = make_uasset_string(std::string(), out_json, error);
                if (string_status != UASSET_OK) {
                    return string_status;
                }
                *out_consumed = 0U;
                return UASSET_OK;
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            libuasset::ParseLimits limits;
            ValueResult<libuasset::FString> json = reader.read_fstring(limits);
            if (!json) {
                return set_error(error, json.error());
            }
            const std::string text = json->to_utf8();
            const uasset_status string_status = make_uasset_string(text, out_json, error);
            if (string_status != UASSET_OK) {
                return string_status;
            }
            *out_consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected asset import data decode failure");
}

uasset_status uasset_material_shader_maps_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                         uasset_byte_range* out_blocks, uint32_t capacity,
                                         uint32_t* out_count, uint64_t* out_consumed,
                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_count == nullptr ||
                out_consumed == nullptr || (out_blocks == nullptr && capacity != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            std::int32_t count = 0;
            libuasset::Status status = reader.read_i32(count);
            const std::size_t max_entries = libuasset::bounded_limit(
                libuasset::effective_max_entries(libuasset::ParseLimits{}), GMaxListEntries);
            if (!status || count < 0 || static_cast<std::uint32_t>(count) > max_entries) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Shader map resource count is invalid", GSection);
            }
            if (static_cast<std::uint64_t>(count) > reader.remaining() / GMinShaderMapEntryBytes) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Shader map resource count exceeds remaining bytes", GSection);
            }
            std::vector<uasset_byte_range> staged_blocks;
            if (out_blocks != nullptr && capacity != 0U) {
                std::size_t staged_count = static_cast<std::size_t>(count);
                if (staged_count > static_cast<std::size_t>(capacity)) {
                    staged_count = static_cast<std::size_t>(capacity);
                }
                staged_blocks.reserve(staged_count);
            }
            for (std::int32_t index = 0; index < count; ++index) {
                std::int32_t byte_length = 0;
                status = reader.read_i32(byte_length);
                if (!status || byte_length < 0) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Shader map resource length is invalid", GSection);
                }
                const std::uint64_t offset = reader.position();
                const std::uint64_t length = static_cast<std::uint64_t>(byte_length);
                if (length > reader.remaining()) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Shader map resource bytes are truncated", GSection);
                }
                status = reader.skip(length);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Shader map resource bytes are truncated", GSection);
                }
                if (out_blocks != nullptr && static_cast<std::uint32_t>(index) < capacity) {
                    uasset_byte_range range{};
                    range.offset = offset;
                    range.size = length;
                    staged_blocks.push_back(range);
                }
            }
            if (out_blocks != nullptr) {
                for (std::size_t index = 0U; index < staged_blocks.size(); ++index) {
                    out_blocks[index] = staged_blocks[index];
                }
            }
            *out_count = static_cast<uint32_t>(count);
            *out_consumed = reader.position();
            return UASSET_OK;
        },
        GSection, "Unexpected material shader maps decode failure");
}

uasset_status uasset_expression_input_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                     uint8_t pins_store_fname, uint8_t material_input,
                                     uasset_expression_input_info* out, size_t* out_consumed,
                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            uasset_expression_input_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            libuasset::Status status = reader.read_i32(result.expression_ref);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "ExpressionInput reference is truncated", GSection);
            }
            status = reader.read_i32(result.output_index);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "ExpressionInput OutputIndex is truncated", GSection);
            }
            if (pins_store_fname != 0U) {
                libuasset::NameRef input_name;
                status = reader.read_name_ref(input_name);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "ExpressionInput InputName is truncated", GSection);
                }
                result.has_input_name = 1U;
                result.input_name_index = input_name.index;
                result.input_name_number = input_name.number;
            }
            std::int32_t* const masks[5] = {&result.mask, &result.mask_r, &result.mask_g,
                                            &result.mask_b, &result.mask_a};
            for (std::size_t index = 0U; index < GExpressionMaskCount; ++index) {
                status = reader.read_i32(*masks[index]);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "ExpressionInput mask field is truncated", GSection);
                }
            }
            if (material_input != 0U) {
                bool use_constant = false;
                status = reader.read_bool32(use_constant);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "ExpressionInput UseConstant bool is truncated or invalid",
                                        GSection);
                }
                result.has_use_constant = 1U;
                result.use_constant = use_constant ? 1U : 0U;
            }
            result.opaque_tail_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected expression input decode failure");
}

uasset_status uasset_texture2d_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                     uasset_texture2d_prefix_info* out, size_t* out_consumed,
                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            std::uint8_t global_flags = 0U;
            std::uint8_t class_flags = 0U;
            libuasset::Status status = reader.read_u8(global_flags);
            status = status ? reader.read_u8(class_flags) : status;
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Texture2D strip flags are truncated", GSection);
            }
            bool cooked = false;
            status = reader.read_bool32(cooked);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Texture2D bCooked bool is truncated or invalid", GSection);
            }
            uasset_texture2d_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.global_strip_flags = global_flags;
            result.class_strip_flags = class_flags;
            classify_strip_flags(global_flags, result.editor_only_strip_flag,
                                 result.audio_visual_strip_flag,
                                 result.needed_for_cooking_strip_flag, result.unknown_global_bits,
                                 result.has_unknown_global_bits);
            result.b_cooked = cooked ? 1U : 0U;
            result.has_cooked_platform_block = cooked ? 1U : 0U;
            result.platform_block_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected texture header decode failure");
}

uasset_status uasset_texture2d_validate_uncooked(const uasset_texture2d_prefix_info* info, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Header info is required",
                                    GSection);
            }
            if (info->b_cooked != 0U || info->has_cooked_platform_block != 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_COOKED,
                                    "Cooked UTexture2D platform data is outside uncooked scope",
                                    GSection);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected texture uncooked validation failure");
}

uasset_status uasset_sound_wave_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                      uint8_t has_legacy_compression_name,
                                      uasset_sound_wave_prefix_info* out, size_t* out_consumed,
                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            std::uint32_t flags = 0U;
            libuasset::Status status = reader.read_u32(flags);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "SoundWave Flags is truncated", GSection);
            }
            uasset_sound_wave_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.flags = flags;
            result.unknown_flags = flags & ~GSoundKnownFlagsMask;
            result.has_unknown_flags = result.unknown_flags != 0U ? 1U : 0U;
            result.is_cooked = (flags & GSoundFlagCooked) != 0U ? 1U : 0U;
            result.has_owner_loading_behavior = (flags & GSoundFlagOwnerLoading) != 0U ? 1U : 0U;
            result.loading_behavior =
                static_cast<uint8_t>((flags >> GSoundLoadingShift) & GSoundLoadingMask);
            if (has_legacy_compression_name != 0U) {
                libuasset::NameRef name;
                status = reader.read_name_ref(name);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Legacy SoundWave compression name is truncated", GSection);
                }
                result.has_legacy_compression_name = 1U;
                result.legacy_compression_index = name.index;
                result.legacy_compression_number = name.number;
            }
            result.opaque_tail_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected sound wave prefix decode failure");
}

uasset_status uasset_material_interface_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uint8_t has_saved_cached_data_gate,
                                              uasset_material_interface_prefix_info* out,
                                              size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            uasset_material_interface_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            if (has_saved_cached_data_gate != 0U) {
                libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                               swapped != 0U);
                bool saved = false;
                const libuasset::Status status = reader.read_bool32(saved);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "bSavedCachedExpressionData is truncated or invalid",
                                        GSection);
                }
                result.has_saved_cached_expression_data = saved ? 1U : 0U;
                result.opaque_tail_offset = reader.position();
                *out_consumed = static_cast<size_t>(reader.position());
            } else {
                result.opaque_tail_offset = 0U;
                *out_consumed = 0U;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected material interface prefix decode failure");
}

uasset_status uasset_static_mesh_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                       uint8_t has_nav_collision_ref,
                                       uasset_static_mesh_prefix_info* out, size_t* out_consumed,
                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            uasset_static_mesh_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            libuasset::Status status = reader.read_u8(result.global_strip_flags);
            status = status ? reader.read_u8(result.class_strip_flags) : status;
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh strip flags are truncated", GSection);
            }
            classify_strip_flags(result.global_strip_flags, result.editor_only_strip_flag,
                                 result.audio_visual_strip_flag,
                                 result.needed_for_cooking_strip_flag, result.unknown_global_bits,
                                 result.has_unknown_global_bits);
            bool cooked = false;
            status = reader.read_bool32(cooked);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh bCooked is truncated or invalid", GSection);
            }
            result.b_cooked = cooked ? 1U : 0U;
            status = reader.read_i32(result.body_setup_ref);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh BodySetup reference is truncated", GSection);
            }
            if (has_nav_collision_ref != 0U) {
                status = reader.read_i32(result.nav_collision_ref);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "StaticMesh NavCollision reference is truncated", GSection);
                }
                result.has_nav_collision_ref = 1U;
            }
            libuasset::Guid lighting_guid;
            status = reader.read_guid(lighting_guid);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh LightingGuid is truncated", GSection);
            }
            result.lighting_guid_words[0] = lighting_guid.a;
            result.lighting_guid_words[1] = lighting_guid.b;
            result.lighting_guid_words[2] = lighting_guid.c;
            result.lighting_guid_words[3] = lighting_guid.d;
            result.opaque_tail_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected static mesh prefix decode failure");
}

uasset_status uasset_sound_cue_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                     uint8_t has_strip_and_graph, uasset_sound_cue_prefix_info* out,
                                     size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            uasset_sound_cue_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            if (has_strip_and_graph == 0U) {
                result.opaque_tail_offset = 0U;
                *out = result;
                *out_consumed = 0U;
                return UASSET_OK;
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            libuasset::Status status = reader.read_u8(result.global_strip_flags);
            status = status ? reader.read_u8(result.class_strip_flags) : status;
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "SoundCue strip flags are truncated", GSection);
            }
            classify_strip_flags(result.global_strip_flags, result.editor_only_strip_flag,
                                 result.audio_visual_strip_flag,
                                 result.needed_for_cooking_strip_flag, result.unknown_global_bits,
                                 result.has_unknown_global_bits);
            status = reader.read_i32(result.sound_cue_graph_ref);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "SoundCueGraph reference is truncated", GSection);
            }
            result.has_strip_and_graph = 1U;
            result.opaque_tail_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected sound cue prefix decode failure");
}

uasset_status uasset_package_decode_data_table_header(const uasset_package* package, uint32_t export_index,
                                              int32_t* out_num_rows, uint64_t* out_data_offset,
                                              uint64_t* out_data_size, uint8_t* out_is_opaque,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_num_rows == nullptr || out_data_offset == nullptr ||
                out_data_size == nullptr || out_is_opaque == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (*class_path != GDataTableClassPath) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.DataTable", GSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status discovery = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            if (discovery != UASSET_OK) {
                return discovery;
            }
            uasset_tagged_property_list_release(list);
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "DataTable native tail offset exceeds payload", GSection);
            }
            libuasset::BinaryReader reader(payload, source.byte_swapped);
            libuasset::Status seek = reader.seek(frame.native_tail_offset);
            if (!seek) {
                return set_error(error, seek.error());
            }
            std::int32_t num_rows = 0;
            const libuasset::Status read = reader.read_i32(num_rows);
            const std::size_t max_rows = libuasset::bounded_limit(
                libuasset::effective_max_entries(source.limits), GMaxListEntries);
            if (!read || num_rows < 0 || static_cast<std::uint32_t>(num_rows) > max_rows) {
                return set_error(error, libuasset::bounded_limit_error(
                                            libuasset::ErrorCategory::malformed_structure,
                                            "DataTable NumRows is invalid or truncated", GSection,
                                            "data_table.num_rows", max_rows));
            }
            *out_num_rows = num_rows;
            *out_data_offset = frame.native_tail_offset;
            *out_data_size = payload.size() - frame.native_tail_offset;
            *out_is_opaque = 1U;
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable header decode failure");
}
