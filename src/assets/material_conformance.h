// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_types.h"

namespace libuasset {

/** Version-derived material native gates from specification 21.1. */
struct MaterialNativeGates {
    bool core_material_input_native = true;
    bool framework_pins_store_fname = true;
    bool fortnite_linear_color = true;
    bool rendering_material_attribute_layer_parameters = true;
    bool ue5main_material_saved_cached_data = true;
    bool ue5release_material_interface_saved_cached_data = true;
    bool ue5main_base_property_overrides_thin_surface = true;
    bool release_material_layers_refactor = true;
    bool rendering_nanite_force_usage = true;
    bool legacy_material_compile_outputs = false;
    bool legacy_interface_cached_data_window = false;
    bool legacy_instance_base_property_overrides = false;
    bool legacy_instance_base_property_phase2 = false;
    bool legacy_instance_dithered_lod = false;
};

/** Derives numeric custom-version gates; caller sets unpinned UE4 gates. */
MaterialNativeGates material_native_gates_from_versions(const VersionView& versions) noexcept;

/** Material expression-input constant layout kinds. */
enum class MaterialInputKind : std::uint32_t {
    expression_only = 0,
    color = 1,
    scalar = 2,
    shading_model = 3,
    substrate = 4,
    vector = 5,
    vector2 = 6,
};

/** Decoded FExpressionInput and typed material-input constant tail. */
struct MaterialExpressionInput {
    std::int32_t expression_ref = 0;
    std::int32_t output_index = 0;
    bool has_input_name_fname = false;
    NameRef input_name{};
    std::string legacy_input_name_utf8;
    std::array<std::int32_t, 5> masks{};
    MaterialInputKind kind = MaterialInputKind::expression_only;
    bool has_use_constant = false;
    bool use_constant = false;
    bool has_constant = false;
    bool linear_color = true;
    std::uint32_t word_value = 0;
    std::array<float, 4> float_values{};
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Description of an FExpressionInput and constant tail to encode. */
struct MaterialExpressionInputWrite {
    std::int32_t expression_ref = 0;
    std::int32_t output_index = 0;
    bool pins_store_fname = true;
    NameRef input_name{};
    std::string legacy_input_name_utf8;
    std::array<std::int32_t, 5> masks{};
    MaterialInputKind kind = MaterialInputKind::expression_only;
    bool use_constant = false;
    bool linear_color = true;
    std::uint32_t word_value = 0;
    std::array<float, 4> float_values{};
};

/** Decodes FExpressionInput plus typed constant tail (DESGAP-016). */
ValueResult<MaterialExpressionInput>
decode_material_expression_input(bool swapped, std::span<const std::uint8_t> bytes,
                                 const MaterialNativeGates& gates, MaterialInputKind kind,
                                 const char* section = "material-conformance");

/** Encodes FExpressionInput plus typed constant tail. */
ValueResult<std::vector<std::uint8_t>>
encode_material_expression_input(bool swapped, const MaterialExpressionInputWrite& input,
                                 const MaterialNativeGates& gates,
                                 const char* section = "material-conformance");

/** One FMaterialResourceLocOnDisk descriptor (7 wire bytes). */
struct MaterialResourceLocation {
    std::uint32_t offset = 0U;
    std::uint8_t feature_level = 0U;
    std::uint8_t quality_level = 0U;
    std::uint8_t reserved = 0U;
};

/** Decoded inline shared shader-map container framing. */
struct MaterialShaderMapContainer {
    std::uint32_t resource_count = 0U;
    std::vector<std::string> names;
    std::vector<MaterialResourceLocation> locations;
    std::uint64_t bytes_offset = 0U;
    std::uint64_t bytes_size = 0U;
    std::vector<std::span<const std::uint8_t>> resources;
    std::size_t consumed = 0U;
};

/** Decodes NumResourcesToSave and one shared packed FMaterialResourceMemoryWriter block. */
ValueResult<MaterialShaderMapContainer>
decode_material_shader_map_container(bool swapped, std::span<const std::uint8_t> bytes,
                                     const ParseLimits& limits = ParseLimits{},
                                     const char* section = "material-conformance");

/** Encodes the shared packed shader-map container framing. */
ValueResult<std::vector<std::uint8_t>> encode_material_shader_map_container(
    bool swapped, std::span<const std::string> names,
    std::span<const MaterialResourceLocation> locations, std::span<const std::uint8_t> packed_bytes,
    const ParseLimits& limits = ParseLimits{}, const char* section = "material-conformance");

/** Decoded per-resource bCooked/bValid prefix. */
struct MaterialShaderMapResourcePrefix {
    bool has_b_cooked = false;
    bool b_cooked = false;
    bool has_b_valid = false;
    bool b_valid = false;
    std::uint64_t opaque_tail_offset = 0U;
    std::size_t consumed = 0U;
};

/** Decodes one resource's bCooked and optional bValid bool32 prefix. */
ValueResult<MaterialShaderMapResourcePrefix>
decode_material_shader_map_resource_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                                           const char* section = "material-conformance");

/** Encodes one resource's bCooked and optional bValid bool32 prefix. */
ValueResult<std::vector<std::uint8_t>>
encode_material_shader_map_resource_prefix(bool swapped, bool b_cooked, bool b_valid,
                                           const char* section = "material-conformance");

/** Decoded legacy UMaterialInstance base-property native block. */
struct MaterialLegacyBasePropertyOverrides {
    bool override_base_properties_deprecated = false;
    bool has_property_overrides = false;
    bool override_opacity_mask_clip = false;
    float opacity_mask_clip = 0.0F;
    bool override_blend_mode = false;
    std::uint8_t blend_mode = 0U;
    bool override_shading_model = false;
    std::uint8_t shading_model = 0U;
    bool override_two_sided = false;
    bool two_sided = false;
    bool override_thin_surface = false;
    bool thin_surface = false;
    bool override_dithered_lod = false;
    bool dithered_lod = false;
    std::size_t consumed = 0U;
};

/** Decodes the pre-FIX_MATERIAL_PROPERTY_OVERRIDE_SERIALIZE legacy MI block. */
ValueResult<MaterialLegacyBasePropertyOverrides>
decode_material_legacy_base_property_overrides(bool swapped, std::span<const std::uint8_t> bytes,
                                               const MaterialNativeGates& gates,
                                               const char* section = "material-conformance");

/** Encodes the legacy MI base-property native block. */
ValueResult<std::vector<std::uint8_t>> encode_material_legacy_base_property_overrides(
    bool swapped, const MaterialLegacyBasePropertyOverrides& overrides,
    const MaterialNativeGates& gates, const char* section = "material-conformance");

/** FMaterialParameterInfo native layout: FName, uint8 association, int32 index. */
struct MaterialParameterInfo {
    NameRef name{};
    std::uint8_t association = 0U;
    std::int32_t index = 0;
};

/** Decoded FStaticSwitchParameter. */
struct StaticSwitchParameter {
    MaterialParameterInfo parameter_info{};
    bool has_legacy_name = false;
    NameRef legacy_name{};
    bool value = false;
    bool override_value = false;
    Guid expression_guid{};
    std::size_t consumed = 0U;
};

/** Decoded FStaticComponentMaskParameter. */
struct StaticComponentMaskParameter {
    MaterialParameterInfo parameter_info{};
    bool has_legacy_name = false;
    NameRef legacy_name{};
    bool r = false;
    bool g = false;
    bool b = false;
    bool a = false;
    bool override_value = false;
    Guid expression_guid{};
    std::size_t consumed = 0U;
};

/** Decoded FStaticTerrainLayerWeightParameter. */
struct StaticTerrainLayerWeightParameter {
    bool has_parameter_info = false;
    MaterialParameterInfo parameter_info{};
    bool has_legacy_name = false;
    NameRef legacy_name{};
    bool has_dummy_blend_bool = false;
    bool dummy_blend_bool = false;
    std::int32_t weightmap_index = 0;
    bool has_legacy_override = false;
    bool override_value_deprecated = false;
    Guid dummy_guid{};
    std::size_t consumed = 0U;
};

/** Decoded FStaticMaterialLayersParameter prefix (value tail remains opaque). */
struct StaticMaterialLayersParameter {
    MaterialParameterInfo parameter_info{};
    bool override_value = false;
    Guid expression_guid{};
    bool has_legacy_value = false;
    std::uint64_t legacy_value_offset = 0U;
    std::size_t consumed = 0U;
};

/** Decodes FStaticSwitchParameter (FName below Rendering 21, else ParameterInfo). */
ValueResult<StaticSwitchParameter>
decode_material_static_switch_parameter(bool swapped, std::span<const std::uint8_t> bytes,
                                        bool has_parameter_info_gate,
                                        const char* section = "material-conformance");

/** Encodes FStaticSwitchParameter. */
ValueResult<std::vector<std::uint8_t>>
encode_material_static_switch_parameter(bool swapped, const StaticSwitchParameter& parameter,
                                        bool has_parameter_info_gate,
                                        const char* section = "material-conformance");

/** Decodes FStaticComponentMaskParameter. */
ValueResult<StaticComponentMaskParameter>
decode_material_static_component_mask_parameter(bool swapped, std::span<const std::uint8_t> bytes,
                                                bool has_parameter_info_gate,
                                                const char* section = "material-conformance");

/** Encodes FStaticComponentMaskParameter. */
ValueResult<std::vector<std::uint8_t>> encode_material_static_component_mask_parameter(
    bool swapped, const StaticComponentMaskParameter& parameter, bool has_parameter_info_gate,
    const char* section = "material-conformance");

/** Decodes FStaticTerrainLayerWeightParameter with Rendering/Fortnite gates. */
ValueResult<StaticTerrainLayerWeightParameter>
decode_material_static_terrain_layer_weight_parameter(
    bool swapped, std::span<const std::uint8_t> bytes, bool rendering_has_parameter_info_gate,
    bool fortnite_terrain_weights_are_parameters_gate, bool fortnite_has_blend_type_gate,
    bool editor_only, const char* section = "material-conformance");

/** Encodes FStaticTerrainLayerWeightParameter. */
ValueResult<std::vector<std::uint8_t>> encode_material_static_terrain_layer_weight_parameter(
    bool swapped, const StaticTerrainLayerWeightParameter& parameter,
    bool rendering_has_parameter_info_gate, bool fortnite_terrain_weights_are_parameters_gate,
    bool fortnite_has_blend_type_gate, bool editor_only,
    const char* section = "material-conformance");

/** Decodes FStaticMaterialLayersParameter prefix and legacy value offset. */
ValueResult<StaticMaterialLayersParameter>
decode_material_static_material_layers_parameter(bool swapped, std::span<const std::uint8_t> bytes,
                                                 bool release_has_refactored_value_gate,
                                                 const char* section = "material-conformance");

/** Encodes FStaticMaterialLayersParameter with optional opaque legacy value tail. */
ValueResult<std::vector<std::uint8_t>> encode_material_static_material_layers_parameter(
    bool swapped, const StaticMaterialLayersParameter& parameter,
    std::span<const std::uint8_t> legacy_value, bool release_has_refactored_value_gate,
    const char* section = "material-conformance");

/** Decoded UMaterial post-Super native tail fields and gate order. */
struct MaterialNativeTailDecode {
    bool has_shader_maps = false;
    MaterialShaderMapContainer shader_maps;
    bool has_legacy_cached_bool = false;
    bool legacy_cached_bool = false;
    bool has_legacy_cached_payload = false;
    std::uint64_t legacy_cached_payload_offset = 0U;
    bool has_force_nanite_usage = false;
    bool force_nanite_usage = false;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
    std::size_t consumed = 0U;
};

/**
 * Decodes the documented UMaterial post-Super native field order:
 * inline shader maps (or opaque legacy resource), legacy cached-expression bool
 * window, then gated bForceNaniteUsage. Unparsed tails remain opaque.
 */
ValueResult<MaterialNativeTailDecode> decode_material_native_tail(
    bool swapped, std::span<const std::uint8_t> bytes, const MaterialNativeGates& gates,
    const ParseLimits& limits = ParseLimits{}, const char* section = "material-conformance");

/** Encodes the documented UMaterial post-Super native field order. */
ValueResult<std::vector<std::uint8_t>> encode_material_native_tail(
    bool swapped, const MaterialNativeTailDecode& tail, const MaterialNativeGates& gates,
    const ParseLimits& limits = ParseLimits{}, const char* section = "material-conformance");

} // namespace libuasset
