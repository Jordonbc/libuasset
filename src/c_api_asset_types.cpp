#include <libuasset/libuasset_asset_types.h>

#include <array>
#include <cstring>
#include <span>
#include <string>
#include <string_view>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_object_properties.h"
#include "package.h"
#include "package_tables.h"

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "asset-types";
constexpr const char* GDataTableClassPath = "/Script/Engine.DataTable";
constexpr std::size_t GExpressionMaskCount = 5U;
constexpr std::uint32_t GMaxListEntries = 1U << 20;
constexpr std::uint32_t GSoundFlagCooked = 0x1U;
constexpr std::uint32_t GSoundFlagOwnerLoading = 0x2U;
constexpr unsigned GSoundLoadingShift = 2U;
constexpr std::uint32_t GSoundLoadingMask = 0x7U;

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
    {"/Script/Engine.DataAsset", LU_ASSET_FAMILY_DATA_ASSET, true, false, false, false, false},
    {"/Script/Engine.PrimaryDataAsset", LU_ASSET_FAMILY_PRIMARY_DATA_ASSET, true, false, false, false,
     false},
    {"/Script/Engine.DataTable", LU_ASSET_FAMILY_DATA_TABLE, true, true, true, true, false},
    {"/Script/Engine.MaterialInterface", LU_ASSET_FAMILY_MATERIAL_INTERFACE, true, true, true, false,
     false},
    {"/Script/Engine.Material", LU_ASSET_FAMILY_MATERIAL, true, true, true, false, false},
    {"/Script/Engine.MaterialFunction", LU_ASSET_FAMILY_MATERIAL_FUNCTION, true, true, true, false,
     false},
    {"/Script/Engine.MaterialInstance", LU_ASSET_FAMILY_MATERIAL_INSTANCE, true, true, true, false,
     false},
    {"/Script/Engine.MaterialInstanceConstant", LU_ASSET_FAMILY_MATERIAL_INSTANCE, true, true, true,
     false, false},
    {"/Script/Engine.MaterialExpression", LU_ASSET_FAMILY_MATERIAL_EXPRESSION, true, false, false,
     false, false},
    {"/Script/Engine.AssetUserData", LU_ASSET_FAMILY_ASSET_USER_DATA, true, false, false, false,
     false},
    {"/Script/Engine.AssetImportData", LU_ASSET_FAMILY_ASSET_IMPORT_DATA, true, true, false, false,
     false},
    {"/Script/Engine.Texture", LU_ASSET_FAMILY_TEXTURE, true, true, false, false, true},
    {"/Script/Engine.Texture2D", LU_ASSET_FAMILY_TEXTURE2D, true, true, true, false, true},
    {"/Script/Engine.StaticMesh", LU_ASSET_FAMILY_STATIC_MESH, true, true, true, false, true},
    {"/Script/Engine.Skeleton", LU_ASSET_FAMILY_SKELETON, true, true, true, false, false},
    {"/Script/Engine.SkeletalMesh", LU_ASSET_FAMILY_SKELETAL_MESH, true, true, true, false, true},
    {"/Script/Engine.AnimSequenceBase", LU_ASSET_FAMILY_ANIM_SEQUENCE_BASE, true, true, true, false,
     false},
    {"/Script/Engine.AnimSequence", LU_ASSET_FAMILY_ANIM_SEQUENCE, true, true, true, false, false},
    {"/Script/Engine.SoundWave", LU_ASSET_FAMILY_SOUND_WAVE, true, true, true, false, true},
    {"/Script/Engine.SoundCue", LU_ASSET_FAMILY_SOUND_CUE, true, true, false, false, false},
    {"/Script/Engine.SoundBase", LU_ASSET_FAMILY_SOUND_BASE, true, false, false, false, false},
    {"/Script/UMG.WidgetBlueprintGeneratedClass", LU_ASSET_FAMILY_WIDGET_BG_CLASS, true, true, true,
     false, false},
    {"/Script/UMG.WidgetTree", LU_ASSET_FAMILY_WIDGET_TREE, true, false, false, false, false},
    {"/Script/UMG.UserWidget", LU_ASSET_FAMILY_USER_WIDGET, true, false, false, false, false},
    {"/Script/AIModule.BehaviorTree", LU_ASSET_FAMILY_BEHAVIOR_TREE, true, false, false, false,
     false},
    {"/Script/AIModule.BlackboardData", LU_ASSET_FAMILY_BLACKBOARD_DATA, true, false, false, false,
     false},
    {"/Script/EnhancedInput.InputMappingContext", LU_ASSET_FAMILY_INPUT_MAPPING_CONTEXT, true, false,
     true, false, false},
    {"/Script/EnhancedInput.InputAction", LU_ASSET_FAMILY_INPUT_ACTION, true, false, false, false,
     false},
    {"/Script/Engine.World", LU_ASSET_FAMILY_WORLD, true, true, true, false, false},
    {"/Script/Engine.Level", LU_ASSET_FAMILY_LEVEL, true, true, true, false, false},
    {"/Script/Engine.WorldPartition", LU_ASSET_FAMILY_WORLD_PARTITION, true, true, false, false,
     false},
    {"/Script/Engine.Actor", LU_ASSET_FAMILY_ACTOR, true, true, false, false, false},
    {"/Script/Engine.ActorComponent", LU_ASSET_FAMILY_ACTOR_COMPONENT, true, true, false, false,
     false},
    {"/Script/Engine.LevelInstance", LU_ASSET_FAMILY_LEVEL_INSTANCE, true, true, false, false,
     false},
    {"/Script/Engine.WorldDataLayers", LU_ASSET_FAMILY_WORLD_DATA_LAYERS, true, true, false, false,
     false},
    {"/Script/Engine.DataLayerInstance", LU_ASSET_FAMILY_DATA_LAYER_INSTANCE, true, true, false,
     false, false},
    {"/Script/Engine.WorldSettings", LU_ASSET_FAMILY_WORLD_SETTINGS, true, true, false, false,
     false},
    {"/Script/Engine.WorldComposition", LU_ASSET_FAMILY_WORLD_COMPOSITION, true, true, true, false,
     false},
    {"/Script/LevelSequence.LevelSequence", LU_ASSET_FAMILY_LEVEL_SEQUENCE, true, true, true, false,
     false},
    {"/Script/ControlRig.ControlRig", LU_ASSET_FAMILY_CONTROL_RIG, true, true, true, false, false},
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

lu_status lu_asset_classify_class_path(const char* class_path, lu_asset_class_info* out,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (class_path == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Class path and output are required", GSection);
            }
            lu_asset_class_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            const AssetClassRow* row = find_class_row(class_path);
            if (row == nullptr) {
                if (std::string_view(class_path).find("Niagara") != std::string_view::npos) {
                    result.family = LU_ASSET_FAMILY_NIAGARA;
                    result.has_tagged_properties = 1U;
                    result.has_opaque_native_block = 1U;
                } else {
                    result.family = LU_ASSET_FAMILY_UNKNOWN;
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
            return LU_OK;
        },
        GSection, "Unexpected asset class classification failure");
}

lu_status lu_asset_import_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                      uint8_t has_json_blob, lu_string* out_json,
                                      size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_json == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            if (has_json_blob == 0U) {
                const lu_status string_status = make_lu_string(std::string(), out_json, error);
                if (string_status != LU_OK) {
                    return string_status;
                }
                *out_consumed = 0U;
                return LU_OK;
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            libuasset::ParseLimits limits;
            ValueResult<libuasset::FString> json = reader.read_fstring(limits);
            if (!json) {
                return set_error(error, json.error());
            }
            const std::string text = json->to_utf8();
            const lu_status string_status = make_lu_string(text, out_json, error);
            if (string_status != LU_OK) {
                return string_status;
            }
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected asset import data decode failure");
}

lu_status lu_material_shader_maps_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                         lu_byte_range* out_blocks, uint32_t capacity,
                                         uint32_t* out_count, uint64_t* out_consumed,
                                         lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out_count == nullptr ||
                out_consumed == nullptr || (out_blocks == nullptr && capacity != 0U)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            std::int32_t count = 0;
            libuasset::Status status = reader.read_i32(count);
            if (!status || count < 0 || static_cast<std::uint32_t>(count) > GMaxListEntries) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Shader map resource count is invalid", GSection);
            }
            for (std::int32_t index = 0; index < count; ++index) {
                std::int32_t byte_length = 0;
                status = reader.read_i32(byte_length);
                if (!status || byte_length < 0) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "Shader map resource length is invalid", GSection);
                }
                const std::uint64_t offset = reader.position();
                const std::uint64_t length = static_cast<std::uint64_t>(byte_length);
                if (length > reader.remaining()) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "Shader map resource bytes are truncated", GSection);
                }
                status = reader.skip(length);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "Shader map resource bytes are truncated", GSection);
                }
                if (out_blocks != nullptr && static_cast<std::uint32_t>(index) < capacity) {
                    out_blocks[index].offset = offset;
                    out_blocks[index].size = length;
                }
            }
            *out_count = static_cast<uint32_t>(count);
            *out_consumed = reader.position();
            return LU_OK;
        },
        GSection, "Unexpected material shader maps decode failure");
}

lu_status lu_expression_input_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                     uint8_t pins_store_fname, lu_expression_input_info* out,
                                     size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            lu_expression_input_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            libuasset::Status status = reader.read_i32(result.expression_ref);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "ExpressionInput reference is truncated", GSection);
            }
            status = reader.read_i32(result.output_index);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "ExpressionInput OutputIndex is truncated", GSection);
            }
            if (pins_store_fname != 0U) {
                libuasset::NameRef input_name;
                status = reader.read_name_ref(input_name);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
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
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "ExpressionInput mask field is truncated", GSection);
                }
            }
            result.opaque_tail_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected expression input decode failure");
}

lu_status lu_texture2d_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                     lu_texture2d_prefix_info* out, size_t* out_consumed,
                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            std::uint8_t global_flags = 0U;
            std::uint8_t class_flags = 0U;
            libuasset::Status status = reader.read_u8(global_flags);
            status = status ? reader.read_u8(class_flags) : status;
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Texture2D strip flags are truncated", GSection);
            }
            bool cooked = false;
            status = reader.read_bool32(cooked);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Texture2D bCooked bool is truncated or invalid", GSection);
            }
            lu_texture2d_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.global_strip_flags = global_flags;
            result.class_strip_flags = class_flags;
            result.b_cooked = cooked ? 1U : 0U;
            result.has_cooked_platform_block = cooked ? 1U : 0U;
            result.platform_block_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected texture header decode failure");
}

lu_status lu_texture2d_validate_uncooked(const lu_texture2d_prefix_info* info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (info == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Header info is required",
                                    GSection);
            }
            if (info->b_cooked != 0U || info->has_cooked_platform_block != 0U) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_COOKED,
                                    "Cooked UTexture2D platform data is outside uncooked scope",
                                    GSection);
            }
            return LU_OK;
        },
        GSection, "Unexpected texture uncooked validation failure");
}

lu_status lu_sound_wave_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                      uint8_t has_legacy_compression_name,
                                      lu_sound_wave_prefix_info* out, size_t* out_consumed,
                                      lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            std::uint32_t flags = 0U;
            libuasset::Status status = reader.read_u32(flags);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "SoundWave Flags is truncated", GSection);
            }
            lu_sound_wave_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.flags = flags;
            result.is_cooked = (flags & GSoundFlagCooked) != 0U ? 1U : 0U;
            result.has_owner_loading_behavior =
                (flags & GSoundFlagOwnerLoading) != 0U ? 1U : 0U;
            result.loading_behavior =
                static_cast<uint8_t>((flags >> GSoundLoadingShift) & GSoundLoadingMask);
            if (has_legacy_compression_name != 0U) {
                libuasset::NameRef name;
                status = reader.read_name_ref(name);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "Legacy SoundWave compression name is truncated", GSection);
                }
                result.has_legacy_compression_name = 1U;
                result.legacy_compression_index = name.index;
                result.legacy_compression_number = name.number;
            }
            result.opaque_tail_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected sound wave prefix decode failure");
}

lu_status lu_anim_compressed_header_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                           uint8_t ddc_curve_names, uint8_t has_bulk_flag_gate,
                                           lu_anim_compressed_header_info* out,
                                           size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            if (ddc_curve_names == 0U) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Non-DDC indexed FName curve name array layout is unresolved",
                                    GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            lu_anim_compressed_header_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            libuasset::Status status = reader.read_i32(result.compressed_raw_data_size);
            if (!status || result.compressed_raw_data_size < 0) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "CompressedRawDataSize is invalid", GSection);
            }
            std::int32_t track_count = 0;
            status = reader.read_i32(track_count);
            if (!status || track_count < 0 || static_cast<std::uint32_t>(track_count) > GMaxListEntries) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Compressed track map count is invalid", GSection);
            }
            result.track_map_count = static_cast<std::uint32_t>(track_count);
            const std::uint64_t track_bytes =
                static_cast<std::uint64_t>(result.track_map_count) * 8U;
            if (track_bytes > reader.remaining()) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Compressed track map is truncated", GSection);
            }
            status = reader.skip(track_bytes);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Compressed track map is truncated", GSection);
            }
            std::int32_t curve_count = 0;
            status = reader.read_i32(curve_count);
            if (!status || curve_count < 0 || static_cast<std::uint32_t>(curve_count) > GMaxListEntries) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Curve name count is invalid", GSection);
            }
            result.curve_count = static_cast<std::uint32_t>(curve_count);
            libuasset::ParseLimits limits;
            for (std::int32_t index = 0; index < curve_count; ++index) {
                ValueResult<libuasset::FString> curve_name = reader.read_fstring(limits);
                if (!curve_name) {
                    return set_error(error, curve_name.error());
                }
            }
            status = reader.read_i32(result.num_bytes);
            if (!status || result.num_bytes < 0) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Compressed NumBytes is invalid", GSection);
            }
            bool use_bulk = false;
            if (has_bulk_flag_gate != 0U) {
                result.has_bulk_data_flag = 1U;
                status = reader.read_bool32(use_bulk);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "bUseBulkDataForLoad bool is truncated or invalid",
                                        GSection);
                }
            }
            result.uses_bulk_data_for_load = use_bulk ? 1U : 0U;
            result.header_end_offset = reader.position();
            if (!use_bulk) {
                result.byte_stream_offset = reader.position();
                if (static_cast<std::uint64_t>(result.num_bytes) > reader.remaining()) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "Inline compressed animation bytes are truncated",
                                        GSection);
                }
            } else {
                result.byte_stream_offset = 0U;
            }
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected animation compressed header decode failure");
}

lu_status lu_material_interface_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                               uint8_t has_saved_cached_data_gate,
                                               lu_material_interface_prefix_info* out,
                                               size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            lu_material_interface_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            if (has_saved_cached_data_gate != 0U) {
                libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                               swapped != 0U);
                bool saved = false;
                const libuasset::Status status = reader.read_bool32(saved);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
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
            return LU_OK;
        },
        GSection, "Unexpected material interface prefix decode failure");
}

lu_status lu_static_mesh_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                       uint8_t has_nav_collision_ref,
                                       lu_static_mesh_prefix_info* out, size_t* out_consumed,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            lu_static_mesh_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            libuasset::Status status = reader.read_u8(result.global_strip_flags);
            status = status ? reader.read_u8(result.class_strip_flags) : status;
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh strip flags are truncated", GSection);
            }
            bool cooked = false;
            status = reader.read_bool32(cooked);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh bCooked is truncated or invalid", GSection);
            }
            result.b_cooked = cooked ? 1U : 0U;
            status = reader.read_i32(result.body_setup_ref);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh BodySetup reference is truncated", GSection);
            }
            if (has_nav_collision_ref != 0U) {
                status = reader.read_i32(result.nav_collision_ref);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "StaticMesh NavCollision reference is truncated", GSection);
                }
                result.has_nav_collision_ref = 1U;
            }
            libuasset::Guid lighting_guid;
            status = reader.read_guid(lighting_guid);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "StaticMesh LightingGuid is truncated", GSection);
            }
            result.lighting_guid_words[0] = lighting_guid.a;
            result.lighting_guid_words[1] = lighting_guid.b;
            result.lighting_guid_words[2] = lighting_guid.c;
            result.lighting_guid_words[3] = lighting_guid.d;
            result.opaque_tail_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected static mesh prefix decode failure");
}

lu_status lu_sound_cue_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                     uint8_t has_strip_and_graph,
                                     lu_sound_cue_prefix_info* out, size_t* out_consumed,
                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            lu_sound_cue_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            if (has_strip_and_graph == 0U) {
                result.opaque_tail_offset = 0U;
                *out = result;
                *out_consumed = 0U;
                return LU_OK;
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            libuasset::Status status = reader.read_u8(result.global_strip_flags);
            status = status ? reader.read_u8(result.class_strip_flags) : status;
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "SoundCue strip flags are truncated", GSection);
            }
            status = reader.read_i32(result.sound_cue_graph_ref);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "SoundCueGraph reference is truncated", GSection);
            }
            result.has_strip_and_graph = 1U;
            result.opaque_tail_offset = reader.position();
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected sound cue prefix decode failure");
}

lu_status lu_package_decode_data_table_header(const lu_package* package, uint32_t export_index,
                                              int32_t* out_num_rows, uint64_t* out_data_offset,
                                              uint64_t* out_data_size, uint8_t* out_is_opaque,
                                              lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_num_rows == nullptr || out_data_offset == nullptr ||
                out_data_size == nullptr || out_is_opaque == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (*class_path != GDataTableClassPath) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.DataTable", GSection);
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            lu_tagged_property_list* list = nullptr;
            const lu_status discovery = lu_package_read_export_properties(
                const_cast<lu_package*>(package), export_index, &frame, &list, error);
            if (discovery != LU_OK) {
                return discovery;
            }
            lu_tagged_property_list_release(list);
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataTable native tail offset exceeds payload", GSection);
            }
            libuasset::BinaryReader reader(payload, source.byte_swapped);
            libuasset::Status seek = reader.seek(frame.native_tail_offset);
            if (!seek) {
                return set_error(error, seek.error());
            }
            std::int32_t num_rows = 0;
            const libuasset::Status read = reader.read_i32(num_rows);
            if (!read || num_rows < 0 ||
                static_cast<std::uint32_t>(num_rows) > GMaxListEntries) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataTable NumRows is invalid or truncated", GSection);
            }
            *out_num_rows = num_rows;
            *out_data_offset = frame.native_tail_offset;
            *out_data_size = payload.size() - frame.native_tail_offset;
            *out_is_opaque = 1U;
            return LU_OK;
        },
        GSection, "Unexpected DataTable header decode failure");
}
