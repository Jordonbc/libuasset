// SPDX-License-Identifier: MPL-2.0

#include "assets/material_conformance.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace libuasset;

void test_expression_inputs() {
    MaterialNativeGates gates;
    for (const bool swapped : {false, true}) {
        MaterialExpressionInputWrite input;
        input.expression_ref = 7;
        input.output_index = -2;
        input.input_name = NameRef{3, 4};
        input.masks = {1, 2, 3, 4, 5};
        input.kind = MaterialInputKind::color;
        input.use_constant = true;
        input.float_values = {0.5F, 0.25F, 0.125F, 1.0F};
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_material_expression_input(swapped, input, gates);
        CHECK(bytes.has_value());
        if (!bytes) {
            continue;
        }
        CHECK(bytes->size() == 8U + 8U + 20U + 4U + 16U);
        const ValueResult<MaterialExpressionInput> decoded =
            decode_material_expression_input(swapped, *bytes, gates, MaterialInputKind::color);
        CHECK(decoded.has_value());
        if (!decoded) {
            continue;
        }
        CHECK(decoded->expression_ref == 7 && decoded->output_index == -2);
        CHECK(decoded->has_input_name_fname && decoded->input_name == (NameRef{3, 4}));
        CHECK(decoded->masks == (std::array<std::int32_t, 5>{1, 2, 3, 4, 5}));
        CHECK(decoded->has_use_constant && decoded->use_constant && decoded->has_constant);
        CHECK(decoded->linear_color && decoded->float_values[3] == 1.0F);
        CHECK(decoded->consumed == bytes->size());
    }

    /* Legacy FString InputName and legacy FColor word before linear-color gate. */
    MaterialNativeGates legacy = gates;
    legacy.framework_pins_store_fname = false;
    legacy.fortnite_linear_color = false;
    MaterialExpressionInputWrite legacy_input;
    legacy_input.pins_store_fname = false;
    legacy_input.legacy_input_name_utf8 = "InputName";
    legacy_input.kind = MaterialInputKind::color;
    legacy_input.use_constant = true;
    legacy_input.word_value = 0x11223344U;
    const ValueResult<std::vector<std::uint8_t>> legacy_bytes =
        encode_material_expression_input(false, legacy_input, legacy);
    CHECK(legacy_bytes.has_value());
    if (legacy_bytes) {
        const ValueResult<MaterialExpressionInput> decoded = decode_material_expression_input(
            false, *legacy_bytes, legacy, MaterialInputKind::color);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(!decoded->has_input_name_fname);
            CHECK(decoded->legacy_input_name_utf8 == "InputName");
            CHECK(!decoded->linear_color && decoded->word_value == 0x11223344U);
        }
    }

    /* Scalar/vector/model constants and expression-only input. */
    for (const MaterialInputKind kind :
         {MaterialInputKind::scalar, MaterialInputKind::shading_model, MaterialInputKind::substrate,
          MaterialInputKind::vector, MaterialInputKind::vector2}) {
        MaterialExpressionInputWrite input;
        input.kind = kind;
        input.use_constant = true;
        input.word_value = 9U;
        input.float_values = {1.0F, 2.0F, 3.0F, 4.0F};
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_material_expression_input(false, input, gates);
        CHECK(bytes.has_value());
        if (!bytes) {
            continue;
        }
        const ValueResult<MaterialExpressionInput> decoded =
            decode_material_expression_input(false, *bytes, gates, kind);
        CHECK(decoded.has_value() && decoded->kind == kind && decoded->use_constant);
        if (decoded) {
            if (kind == MaterialInputKind::scalar) {
                CHECK(decoded->float_values[0] == 1.0F);
            } else if (kind == MaterialInputKind::vector) {
                CHECK(decoded->float_values[2] == 3.0F);
            } else if (kind == MaterialInputKind::vector2) {
                CHECK(decoded->float_values[1] == 2.0F);
            } else {
                CHECK(decoded->word_value == 9U);
            }
        }
    }
    MaterialExpressionInputWrite expression_only;
    expression_only.kind = MaterialInputKind::expression_only;
    const ValueResult<std::vector<std::uint8_t>> expr_bytes =
        encode_material_expression_input(false, expression_only, gates);
    CHECK(expr_bytes.has_value() && expr_bytes->size() == 36U);

    MaterialNativeGates disabled = gates;
    disabled.core_material_input_native = false;
    CHECK(!decode_material_expression_input(false, *expr_bytes, disabled,
                                            MaterialInputKind::expression_only));
    CHECK(!encode_material_expression_input(false, expression_only, disabled));
    const std::array<std::uint8_t, 3> truncated{1U, 2U, 3U};
    CHECK(!decode_material_expression_input(false, truncated, gates,
                                            MaterialInputKind::expression_only));
}

void test_shader_map_container() {
    const std::vector<std::string> names = {"MatA", "MatB"};
    std::vector<std::uint8_t> packed = {'A', 'B', 'C', 'D', 'E'};
    const std::vector<MaterialResourceLocation> locations = {
        MaterialResourceLocation{0U, 5U, 2U, 0U}, MaterialResourceLocation{3U, 5U, 3U, 0U}};
    for (const bool swapped : {false, true}) {
        const ValueResult<std::vector<std::uint8_t>> bytes =
            encode_material_shader_map_container(swapped, names, locations, packed);
        CHECK(bytes.has_value());
        if (!bytes)
            continue;
        const ValueResult<MaterialShaderMapContainer> decoded =
            decode_material_shader_map_container(swapped, *bytes);
        CHECK(decoded.has_value());
        if (!decoded)
            continue;
        CHECK(decoded->resource_count == 2U && decoded->names == names);
        CHECK(decoded->locations.size() == 2U && decoded->locations[1].quality_level == 3U);
        CHECK(decoded->resources.size() == 2U);
        CHECK(decoded->resources[0].size() == 3U && decoded->resources[1].size() == 2U);
        CHECK(std::memcmp(decoded->resources[0].data(), "ABC", 3U) == 0);
        CHECK(std::memcmp(decoded->resources[1].data(), "DE", 2U) == 0);
        CHECK(decoded->consumed == bytes->size());
    }

    /* Known-answer zero-resource form is a single int32 zero. */
    const ValueResult<std::vector<std::uint8_t>> zero =
        encode_material_shader_map_container(false, {}, {}, {});
    CHECK(zero.has_value() && zero->size() == 4U);
    if (zero) {
        CHECK(std::memcmp(zero->data(), "\0\0\0\0", 4U) == 0);
        const ValueResult<MaterialShaderMapContainer> decoded =
            decode_material_shader_map_container(false, *zero);
        CHECK(decoded.has_value() && decoded->resource_count == 0U);
    }

    /* Malformed: negative count, mismatched locations, truncated bytes. */
    const std::vector<std::uint8_t> negative = {0xFFU, 0xFFU, 0xFFU, 0xFFU};
    CHECK(!decode_material_shader_map_container(false, negative));
    std::vector<std::uint8_t> mismatch;
    mismatch.insert(mismatch.end(), {1U, 0U, 0U, 0U}); /* count 1 */
    mismatch.insert(mismatch.end(), {0U, 0U, 0U, 0U}); /* names 0 */
    mismatch.insert(mismatch.end(), {2U, 0U, 0U, 0U}); /* locations 2 */
    CHECK(!decode_material_shader_map_container(false, mismatch));
    const std::vector<std::uint8_t> truncated = {1U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    CHECK(!decode_material_shader_map_container(false, truncated));
}

void test_resource_prefix() {
    const std::vector<std::uint8_t> uncooked = {0U, 0U, 0U, 0U};
    const ValueResult<MaterialShaderMapResourcePrefix> decoded =
        decode_material_shader_map_resource_prefix(false, uncooked);
    CHECK(decoded.has_value() && decoded->b_cooked == false && !decoded->has_b_valid);
    const ValueResult<std::vector<std::uint8_t>> cooked =
        encode_material_shader_map_resource_prefix(false, true, true);
    CHECK(cooked.has_value() && cooked->size() == 8U);
    if (cooked) {
        const ValueResult<MaterialShaderMapResourcePrefix> cooked_decoded =
            decode_material_shader_map_resource_prefix(false, *cooked);
        CHECK(cooked_decoded.has_value() && cooked_decoded->b_cooked &&
              cooked_decoded->has_b_valid && cooked_decoded->b_valid);
    }
}

void test_legacy_base_overrides() {
    MaterialNativeGates gates;
    gates.legacy_instance_base_property_phase2 = true;
    gates.legacy_instance_dithered_lod = true;
    MaterialLegacyBasePropertyOverrides overrides;
    overrides.override_base_properties_deprecated = true;
    overrides.has_property_overrides = true;
    overrides.override_opacity_mask_clip = true;
    overrides.opacity_mask_clip = 0.25F;
    overrides.override_blend_mode = true;
    overrides.blend_mode = 3U;
    overrides.override_shading_model = true;
    overrides.shading_model = 2U;
    overrides.override_two_sided = true;
    overrides.two_sided = true;
    overrides.override_thin_surface = true;
    overrides.thin_surface = true;
    overrides.override_dithered_lod = true;
    overrides.dithered_lod = true;
    const ValueResult<std::vector<std::uint8_t>> bytes =
        encode_material_legacy_base_property_overrides(false, overrides, gates);
    CHECK(bytes.has_value());
    if (bytes) {
        const ValueResult<MaterialLegacyBasePropertyOverrides> decoded =
            decode_material_legacy_base_property_overrides(false, *bytes, gates);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->override_base_properties_deprecated);
            CHECK(decoded->has_property_overrides);
            CHECK(decoded->override_opacity_mask_clip && decoded->opacity_mask_clip == 0.25F);
            CHECK(decoded->override_blend_mode && decoded->blend_mode == 3U);
            CHECK(decoded->override_shading_model && decoded->shading_model == 2U);
            CHECK(decoded->override_two_sided && decoded->two_sided);
            CHECK(decoded->override_thin_surface && decoded->thin_surface);
            CHECK(decoded->override_dithered_lod && decoded->dithered_lod);
            CHECK(decoded->consumed == bytes->size());
        }
    }
    MaterialLegacyBasePropertyOverrides none;
    const ValueResult<std::vector<std::uint8_t>> none_bytes =
        encode_material_legacy_base_property_overrides(false, none, gates);
    CHECK(none_bytes.has_value() && none_bytes->size() == 8U);
}

void test_static_parameters() {
    StaticSwitchParameter switch_parameter;
    switch_parameter.parameter_info = MaterialParameterInfo{NameRef{4, 1}, 2U, 5};
    switch_parameter.value = true;
    switch_parameter.override_value = true;
    switch_parameter.expression_guid = Guid{1U, 2U, 3U, 4U};
    const ValueResult<std::vector<std::uint8_t>> switch_bytes =
        encode_material_static_switch_parameter(false, switch_parameter, true);
    CHECK(switch_bytes.has_value() && switch_bytes->size() == 13U + 4U + 4U + 16U);
    if (switch_bytes) {
        const ValueResult<StaticSwitchParameter> decoded =
            decode_material_static_switch_parameter(false, *switch_bytes, true);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->parameter_info.name == (NameRef{4, 1}));
            CHECK(decoded->parameter_info.association == 2U && decoded->parameter_info.index == 5);
            CHECK(decoded->value && decoded->override_value);
            CHECK(decoded->expression_guid == (Guid{1U, 2U, 3U, 4U}));
        }
    }
    StaticSwitchParameter legacy_switch;
    legacy_switch.has_legacy_name = true;
    legacy_switch.legacy_name = NameRef{9, 0};
    legacy_switch.value = true;
    const ValueResult<std::vector<std::uint8_t>> legacy_switch_bytes =
        encode_material_static_switch_parameter(false, legacy_switch, false);
    CHECK(legacy_switch_bytes.has_value() && legacy_switch_bytes->size() == 8U + 24U);
    if (legacy_switch_bytes) {
        const ValueResult<StaticSwitchParameter> decoded =
            decode_material_static_switch_parameter(false, *legacy_switch_bytes, false);
        CHECK(decoded.has_value() && decoded->has_legacy_name &&
              decoded->legacy_name == (NameRef{9, 0}));
    }

    StaticComponentMaskParameter mask;
    mask.parameter_info = MaterialParameterInfo{NameRef{2, 0}, 1U, 0};
    mask.r = true;
    mask.g = false;
    mask.b = true;
    mask.a = false;
    mask.override_value = true;
    mask.expression_guid = Guid{9U, 8U, 7U, 6U};
    const ValueResult<std::vector<std::uint8_t>> mask_bytes =
        encode_material_static_component_mask_parameter(false, mask, true);
    CHECK(mask_bytes.has_value() && mask_bytes->size() == 13U + 20U + 16U);
    if (mask_bytes) {
        const ValueResult<StaticComponentMaskParameter> decoded =
            decode_material_static_component_mask_parameter(false, *mask_bytes, true);
        CHECK(decoded.has_value() && decoded->r && !decoded->g && decoded->b && !decoded->a &&
              decoded->override_value);
    }

    StaticTerrainLayerWeightParameter terrain;
    terrain.has_parameter_info = true;
    terrain.parameter_info = MaterialParameterInfo{NameRef{5, 0}, 0U, 2};
    terrain.dummy_blend_bool = true;
    terrain.weightmap_index = 11;
    terrain.has_legacy_override = true;
    terrain.override_value_deprecated = true;
    terrain.dummy_guid = Guid{4U, 5U, 6U, 7U};
    const ValueResult<std::vector<std::uint8_t>> terrain_bytes =
        encode_material_static_terrain_layer_weight_parameter(false, terrain, true, false, true,
                                                              true);
    CHECK(terrain_bytes.has_value());
    if (terrain_bytes) {
        const ValueResult<StaticTerrainLayerWeightParameter> decoded =
            decode_material_static_terrain_layer_weight_parameter(false, *terrain_bytes, true,
                                                                  false, true, true);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_parameter_info && decoded->parameter_info.index == 2);
            CHECK(decoded->has_dummy_blend_bool && decoded->dummy_blend_bool);
            CHECK(decoded->weightmap_index == 11);
            CHECK(decoded->has_legacy_override && decoded->override_value_deprecated);
            CHECK(decoded->dummy_guid == (Guid{4U, 5U, 6U, 7U}));
        }
    }

    StaticMaterialLayersParameter layers;
    layers.parameter_info = MaterialParameterInfo{NameRef{8, 0}, 1U, 3};
    layers.override_value = true;
    layers.expression_guid = Guid{2U, 3U, 4U, 5U};
    const std::array<std::uint8_t, 2> value_bytes{0xAAU, 0xBBU};
    const ValueResult<std::vector<std::uint8_t>> layers_bytes =
        encode_material_static_material_layers_parameter(false, layers, value_bytes, true);
    CHECK(layers_bytes.has_value() && layers_bytes->size() == 13U + 4U + 16U + 2U);
    if (layers_bytes) {
        const ValueResult<StaticMaterialLayersParameter> decoded =
            decode_material_static_material_layers_parameter(false, *layers_bytes, true);
        CHECK(decoded.has_value() && decoded->has_legacy_value &&
              decoded->legacy_value_offset == 33U && decoded->consumed == 33U);
    }
}

void test_material_native_tail() {
    MaterialNativeGates gates;
    gates.legacy_interface_cached_data_window = true;
    MaterialNativeTailDecode tail;
    tail.has_shader_maps = true;
    tail.shader_maps.resource_count = 1U;
    tail.shader_maps.names = {"Mat"};
    tail.shader_maps.locations = {MaterialResourceLocation{0U, 5U, 1U, 0U}};
    const std::array<std::uint8_t, 2> resource{'O', 'K'};
    tail.shader_maps.resources = {std::span<const std::uint8_t>(resource)};
    tail.has_force_nanite_usage = true;
    tail.force_nanite_usage = true;
    const ValueResult<std::vector<std::uint8_t>> bytes =
        encode_material_native_tail(false, tail, gates);
    CHECK(bytes.has_value());
    if (!bytes)
        return;
    const ValueResult<MaterialNativeTailDecode> decoded =
        decode_material_native_tail(false, *bytes, gates);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->has_shader_maps && decoded->shader_maps.resource_count == 1U);
        CHECK(decoded->shader_maps.resources.size() == 1U &&
              decoded->shader_maps.resources[0].size() == 2U);
        CHECK(decoded->has_legacy_cached_bool && !decoded->legacy_cached_bool);
        CHECK(decoded->has_force_nanite_usage && decoded->force_nanite_usage);
        CHECK(decoded->opaque_tail_size == 0U);
    }
    /* Zero-resource modern material with nanite gate: count(0) + bool32. */
    MaterialNativeGates modern;
    MaterialNativeTailDecode minimal;
    minimal.has_force_nanite_usage = true;
    const ValueResult<std::vector<std::uint8_t>> minimal_bytes =
        encode_material_native_tail(false, minimal, modern);
    CHECK(minimal_bytes.has_value() && minimal_bytes->size() == 8U);
    if (minimal_bytes) {
        CHECK((*minimal_bytes)[0] == 0U && (*minimal_bytes)[4] == 0U);
    }
}

} // namespace

int main() {
    test_expression_inputs();
    test_shader_map_container();
    test_resource_prefix();
    test_legacy_base_overrides();
    test_static_parameters();
    test_material_native_tail();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.material_native_conformance\n";
        return 0;
    }
    std::cerr << GFailures << " failure(s)\n";
    return 1;
}
