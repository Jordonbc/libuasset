// SPDX-License-Identifier: MPL-2.0

#include "assets/material_conformance.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "format/binary_types.h"
#include "format/expression_input_wire.h"

namespace libuasset {
namespace {

constexpr std::size_t GMaxListEntries = 1U << 20;

std::unexpected<Error> malformed(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::malformed_structure, message, section));
}

std::unexpected<Error> invalid(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::invalid_argument, message, section));
}

std::unexpected<Error> unsupported(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::unsupported_operation, message, section));
}

ValueResult<Guid> read_guid(BinaryReader& reader, const char* section) {
    Guid guid;
    if (!reader.read_guid(guid)) {
        return malformed("Material GUID is truncated", section);
    }
    return guid;
}

ValueResult<NameRef> read_name_ref(BinaryReader& reader, const char* section, const char* message) {
    NameRef name;
    if (!reader.read_name_ref(name)) {
        return malformed(message, section);
    }
    return name;
}

ValueResult<FString> from_utf8_text(const std::string& text, const char* section) {
    ValueResult<FString> string = FString::from_utf8(text);
    if (!string) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Material legacy FString is not valid UTF-8", section));
    }
    return *string;
}

ValueResult<bool> read_bool32(BinaryReader& reader, const char* message, const char* section) {
    bool value = false;
    if (!reader.read_bool32(value)) {
        return malformed(message, section);
    }
    return value;
}

void write_parameter_info(BinaryWriter& writer, const MaterialParameterInfo& info) {
    writer.write_name_ref(info.name);
    writer.write_u8(info.association);
    writer.write_i32(info.index);
}

ValueResult<MaterialParameterInfo> read_parameter_info(BinaryReader& reader, const char* section) {
    MaterialParameterInfo info;
    info.name = NameRef{0, 0};
    ValueResult<NameRef> name =
        read_name_ref(reader, section, "MaterialParameterInfo name is truncated");
    if (!name) {
        return std::unexpected(name.error());
    }
    info.name = *name;
    if (!reader.read_u8(info.association) || !reader.read_i32(info.index)) {
        return malformed("MaterialParameterInfo is truncated", section);
    }
    return info;
}

ExpressionInputTailKind expression_tail_kind(MaterialInputKind kind) noexcept {
    switch (kind) {
    case MaterialInputKind::expression_only:
        return ExpressionInputTailKind::none;
    case MaterialInputKind::color:
        return ExpressionInputTailKind::color;
    case MaterialInputKind::scalar:
        return ExpressionInputTailKind::scalar;
    case MaterialInputKind::shading_model:
        return ExpressionInputTailKind::shading_model;
    case MaterialInputKind::substrate:
        return ExpressionInputTailKind::substrate;
    case MaterialInputKind::vector:
        return ExpressionInputTailKind::vector;
    case MaterialInputKind::vector2:
        return ExpressionInputTailKind::vector2;
    }
    return ExpressionInputTailKind::none;
}

} // namespace

MaterialNativeGates material_native_gates_from_versions(const VersionView& versions) noexcept {
    MaterialNativeGates gates;
    gates.core_material_input_native =
        versions.core_at_least(custom_version::kCoreMaterialInputNativeSerialize);
    gates.framework_pins_store_fname = versions.custom_at_least(
        kFrameworkObjectVersionKey, custom_version::kFrameworkPinsStoreFName);
    gates.fortnite_linear_color =
        versions.fortnite_main_at_least(custom_version::kFortniteMainMaterialInputUsesLinearColor);
    gates.rendering_material_attribute_layer_parameters = versions.custom_at_least(
        kRenderingObjectVersionKey, custom_version::kRenderingMaterialAttributeLayerParameters);
    gates.ue5main_material_saved_cached_data = versions.custom_at_least(
        kUe5MainStreamObjectVersionKey, custom_version::kUe5MainMaterialSavedCachedData);
    gates.ue5release_material_interface_saved_cached_data =
        versions.custom_at_least(kUe5ReleaseStreamObjectVersionKey,
                                 custom_version::kUe5ReleaseMaterialInterfaceSavedCachedData);
    gates.ue5main_base_property_overrides_thin_surface = versions.custom_at_least(
        kUe5MainStreamObjectVersionKey,
        custom_version::kUe5MainMaterialInstanceBasePropertyOverridesThinSurface);
    gates.release_material_layers_refactor = versions.release_at_least(
        custom_version::kReleaseMaterialLayersParameterSerializationRefactor);
    gates.rendering_nanite_force_usage = versions.custom_at_least(
        kRenderingObjectVersionKey, custom_version::kRenderingNaniteForceMaterialUsage);
    return gates;
}

ValueResult<MaterialExpressionInput>
decode_material_expression_input(bool swapped, std::span<const std::uint8_t> bytes,
                                 const MaterialNativeGates& gates, MaterialInputKind kind,
                                 const char* section) {
    if (!gates.core_material_input_native) {
        return unsupported("FExpressionInput native serialization requires CoreObjectVersion "
                           "MaterialInputNativeSerialize",
                           section);
    }
    BinaryReader reader(bytes, swapped);
    const ExpressionInputTailKind tail = expression_tail_kind(kind);
    std::span<const std::uint8_t> legacy_name;
    const ValueResult<ExpressionInputWireFields> fields =
        read_expression_input_wire(reader, gates.framework_pins_store_fname,
                                   gates.fortnite_linear_color, tail, section, &legacy_name);
    if (!fields) {
        return std::unexpected(fields.error());
    }
    MaterialExpressionInput result;
    result.kind = kind;
    result.linear_color = gates.fortnite_linear_color;
    result.expression_ref = fields->expression_ref;
    result.output_index = fields->output_index;
    result.masks = fields->masks;
    if (gates.framework_pins_store_fname) {
        result.has_input_name_fname = true;
        result.input_name = fields->input_name;
    } else {
        BinaryReader legacy_reader(legacy_name, swapped);
        const ValueResult<FString> legacy = legacy_reader.read_fstring(ParseLimits{});
        if (!legacy) {
            return malformed("ExpressionInput legacy InputName FString is truncated", section);
        }
        result.legacy_input_name_utf8 = legacy->to_utf8();
    }
    result.has_use_constant = fields->has_use_constant;
    result.use_constant = fields->use_constant;
    result.has_constant = fields->has_use_constant && fields->use_constant;
    result.word_value = fields->word_value;
    result.float_values = fields->float_values;
    result.opaque_tail_offset = reader.position();
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_material_expression_input(bool swapped, const MaterialExpressionInputWrite& input,
                                 const MaterialNativeGates& gates, const char* section) {
    if (!gates.core_material_input_native) {
        return unsupported("FExpressionInput native serialization requires CoreObjectVersion "
                           "MaterialInputNativeSerialize",
                           section);
    }
    if (input.kind == MaterialInputKind::expression_only && input.use_constant) {
        return invalid("Expression-only material input forbids UseConstant", section);
    }
    if (!gates.framework_pins_store_fname && input.pins_store_fname) {
        return invalid("PinsStoreFName gate is clear; legacy FString InputName is required",
                       section);
    }
    std::vector<std::uint8_t> legacy_bytes;
    if (!gates.framework_pins_store_fname) {
        ValueResult<FString> legacy = from_utf8_text(input.legacy_input_name_utf8, section);
        if (!legacy) {
            return std::unexpected(legacy.error());
        }
        BinaryWriter legacy_writer(swapped);
        const Status written = legacy_writer.write_fstring(*legacy);
        if (!written) {
            return std::unexpected(written.error());
        }
        legacy_bytes = legacy_writer.take_bytes();
    }
    ExpressionInputWireFields fields;
    fields.expression_ref = input.expression_ref;
    fields.output_index = input.output_index;
    fields.input_name = input.input_name;
    fields.masks = input.masks;
    fields.has_use_constant = input.kind != MaterialInputKind::expression_only;
    fields.use_constant = input.use_constant;
    fields.word_value = input.word_value;
    fields.float_values = input.float_values;
    BinaryWriter writer(swapped);
    const Status status = write_expression_input_wire(
        writer, fields, gates.framework_pins_store_fname, gates.fortnite_linear_color,
        expression_tail_kind(input.kind), legacy_bytes, section);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<MaterialShaderMapContainer>
decode_material_shader_map_container(bool swapped, std::span<const std::uint8_t> bytes,
                                     const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    const std::size_t max_entries = effective_max_entries(limits, GMaxListEntries);
    std::int32_t count = 0;
    if (!reader.read_i32(count) || count < 0 || static_cast<std::size_t>(count) > max_entries) {
        return malformed("Shader map resource count is invalid", section);
    }
    MaterialShaderMapContainer result;
    result.resource_count = static_cast<std::uint32_t>(count);
    if (count == 0) {
        result.consumed = static_cast<std::size_t>(reader.position());
        return result;
    }
    std::int32_t name_count = 0;
    if (!reader.read_i32(name_count) || name_count < 0 ||
        static_cast<std::size_t>(name_count) > max_entries) {
        return malformed("Shader map container NumNames is invalid", section);
    }
    result.names.reserve(static_cast<std::size_t>(name_count));
    for (std::int32_t ordinal = 0; ordinal < name_count; ++ordinal) {
        ValueResult<FString> name = reader.read_fstring(limits, limits.max_name_characters);
        if (!name) {
            return malformed("Shader map container name entry is truncated", section);
        }
        result.names.push_back(name->to_utf8());
    }
    std::int32_t location_count = 0;
    if (!reader.read_i32(location_count) || location_count < 0 ||
        static_cast<std::size_t>(location_count) > max_entries) {
        return malformed("Shader map location count is invalid", section);
    }
    if (static_cast<std::uint32_t>(location_count) != result.resource_count) {
        return malformed("Shader map location count disagrees with resource count", section);
    }
    result.locations.reserve(static_cast<std::size_t>(location_count));
    std::uint64_t previous_offset = 0U;
    for (std::int32_t ordinal = 0; ordinal < location_count; ++ordinal) {
        MaterialResourceLocation location;
        if (!reader.read_u32(location.offset) || !reader.read_u8(location.feature_level) ||
            !reader.read_u8(location.quality_level) || !reader.read_u8(location.reserved)) {
            return malformed("Shader map resource location is truncated", section);
        }
        if (ordinal != 0 && location.offset < previous_offset) {
            return malformed("Shader map resource location offsets are not monotonic", section);
        }
        previous_offset = location.offset;
        result.locations.push_back(location);
    }
    std::int32_t byte_count = 0;
    if (!reader.read_i32(byte_count) || byte_count < 0) {
        return malformed("Shader map container byte count is invalid", section);
    }
    if (static_cast<std::uint64_t>(byte_count) > reader.remaining()) {
        return malformed("Shader map container packed bytes are truncated", section);
    }
    result.bytes_offset = reader.position();
    result.bytes_size = static_cast<std::uint64_t>(byte_count);
    const std::uint64_t bytes_start = reader.position();
    if (!result.locations.empty()) {
        for (std::size_t index = 0U; index < result.locations.size(); ++index) {
            const std::uint64_t start = result.locations[index].offset;
            const std::uint64_t end = index + 1U < result.locations.size()
                                          ? result.locations[index + 1U].offset
                                          : result.bytes_size;
            if (start > result.bytes_size || end < start || end > result.bytes_size) {
                return malformed("Shader map resource location lies outside packed bytes", section);
            }
            result.resources.emplace_back(bytes.data() +
                                              static_cast<std::size_t>(bytes_start + start),
                                          static_cast<std::size_t>(end - start));
        }
    }
    const Status skipped = reader.skip(static_cast<std::uint64_t>(byte_count));
    if (!skipped) {
        return malformed("Shader map container packed bytes are truncated", section);
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_material_shader_map_container(bool swapped, std::span<const std::string> names,
                                     std::span<const MaterialResourceLocation> locations,
                                     std::span<const std::uint8_t> packed_bytes,
                                     const ParseLimits& limits, const char* section) {
    const std::size_t max_entries = effective_max_entries(limits, GMaxListEntries);
    if (names.size() > max_entries || locations.size() > max_entries) {
        return invalid("Shader map container entries exceed configured limits", section);
    }
    if (packed_bytes.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return invalid("Shader map packed bytes exceed int32 range", section);
    }
    if (locations.empty()) {
        if (!names.empty() || !packed_bytes.empty()) {
            return invalid("Shader map container with zero resources cannot carry names or bytes",
                           section);
        }
        BinaryWriter writer(swapped);
        writer.write_i32(0);
        return writer.take_bytes();
    }
    std::uint64_t previous = 0U;
    for (std::size_t index = 0U; index < locations.size(); ++index) {
        const std::uint64_t offset = locations[index].offset;
        if (index != 0U && offset < previous) {
            return invalid("Shader map resource location offsets are not monotonic", section);
        }
        const std::uint64_t end =
            index + 1U < locations.size() ? locations[index + 1U].offset : packed_bytes.size();
        if (offset > packed_bytes.size() || end < offset || end > packed_bytes.size()) {
            return invalid("Shader map resource location lies outside packed bytes", section);
        }
        previous = offset;
    }
    if (!locations.empty() && locations.back().offset > packed_bytes.size()) {
        return invalid("Shader map resource location lies outside packed bytes", section);
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(locations.size()));
    writer.write_i32(static_cast<std::int32_t>(names.size()));
    for (const std::string& name : names) {
        ValueResult<FString> string = from_utf8_text(name, section);
        if (!string) {
            return std::unexpected(string.error());
        }
        const Status written = writer.write_fstring(*string);
        if (!written) {
            return std::unexpected(written.error());
        }
    }
    writer.write_i32(static_cast<std::int32_t>(locations.size()));
    for (const MaterialResourceLocation& location : locations) {
        writer.write_u32(location.offset);
        writer.write_u8(location.feature_level);
        writer.write_u8(location.quality_level);
        writer.write_u8(location.reserved);
    }
    writer.write_i32(static_cast<std::int32_t>(packed_bytes.size()));
    writer.write_bytes(packed_bytes);
    return writer.take_bytes();
}

ValueResult<MaterialShaderMapResourcePrefix>
decode_material_shader_map_resource_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                                           const char* section) {
    BinaryReader reader(bytes, swapped);
    MaterialShaderMapResourcePrefix result;
    ValueResult<bool> cooked =
        read_bool32(reader, "Shader map resource bCooked is invalid", section);
    if (!cooked) {
        return std::unexpected(cooked.error());
    }
    result.has_b_cooked = true;
    result.b_cooked = *cooked;
    if (*cooked) {
        ValueResult<bool> valid =
            read_bool32(reader, "Shader map resource bValid is invalid", section);
        if (!valid) {
            return std::unexpected(valid.error());
        }
        result.has_b_valid = true;
        result.b_valid = *valid;
    }
    result.opaque_tail_offset = reader.position();
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_material_shader_map_resource_prefix(bool swapped, bool b_cooked, bool b_valid,
                                           const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_bool32(b_cooked);
    if (b_cooked) {
        writer.write_bool32(b_valid);
    }
    return writer.take_bytes();
}

ValueResult<MaterialLegacyBasePropertyOverrides>
decode_material_legacy_base_property_overrides(bool swapped, std::span<const std::uint8_t> bytes,
                                               const MaterialNativeGates& gates,
                                               const char* section) {
    BinaryReader reader(bytes, swapped);
    MaterialLegacyBasePropertyOverrides result;
    ValueResult<bool> deprecated =
        read_bool32(reader, "Legacy base-property override bool is invalid", section);
    if (!deprecated) {
        return std::unexpected(deprecated.error());
    }
    result.override_base_properties_deprecated = *deprecated;
    ValueResult<bool> has_overrides =
        read_bool32(reader, "bHasPropertyOverrides bool is invalid", section);
    if (!has_overrides) {
        return std::unexpected(has_overrides.error());
    }
    result.has_property_overrides = *has_overrides;
    if (*has_overrides) {
        std::uint8_t opacity_override = 0U;
        if (!reader.read_u8(opacity_override) || opacity_override > 1U) {
            return malformed("Legacy base-property opacity override bool is invalid", section);
        }
        result.override_opacity_mask_clip = opacity_override != 0U;
        if (!reader.read_f32(result.opacity_mask_clip)) {
            return malformed("Legacy base-property OpacityMaskClipValue is truncated", section);
        }
        if (gates.legacy_instance_base_property_phase2) {
            std::uint8_t override_blend = 0U;
            if (!reader.read_u8(override_blend) || override_blend > 1U ||
                !reader.read_u8(result.blend_mode)) {
                return malformed("Legacy base-property BlendMode fields are truncated", section);
            }
            result.override_blend_mode = override_blend != 0U;
            std::uint8_t override_shading = 0U;
            if (!reader.read_u8(override_shading) || override_shading > 1U ||
                !reader.read_u8(result.shading_model)) {
                return malformed("Legacy base-property ShadingModel fields are truncated", section);
            }
            result.override_shading_model = override_shading != 0U;
            std::uint8_t override_two_sided = 0U;
            std::uint8_t two_sided = 0U;
            if (!reader.read_u8(override_two_sided) || override_two_sided > 1U ||
                !reader.read_u8(two_sided) || two_sided > 1U) {
                return malformed("Legacy base-property TwoSided fields are invalid", section);
            }
            result.override_two_sided = override_two_sided != 0U;
            result.two_sided = two_sided != 0U;
        }
        if (gates.ue5main_base_property_overrides_thin_surface) {
            std::uint8_t override_thin = 0U;
            std::uint8_t thin = 0U;
            if (!reader.read_u8(override_thin) || override_thin > 1U || !reader.read_u8(thin) ||
                thin > 1U) {
                return malformed("Legacy base-property ThinSurface fields are invalid", section);
            }
            result.override_thin_surface = override_thin != 0U;
            result.thin_surface = thin != 0U;
        }
        if (gates.legacy_instance_dithered_lod) {
            std::uint8_t override_dithered = 0U;
            std::uint8_t dithered = 0U;
            if (!reader.read_u8(override_dithered) || override_dithered > 1U ||
                !reader.read_u8(dithered) || dithered > 1U) {
                return malformed("Legacy base-property DitheredLOD fields are invalid", section);
            }
            result.override_dithered_lod = override_dithered != 0U;
            result.dithered_lod = dithered != 0U;
        }
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_material_legacy_base_property_overrides(
    bool swapped, const MaterialLegacyBasePropertyOverrides& overrides,
    const MaterialNativeGates& gates, const char* section) {
    if (!overrides.has_property_overrides &&
        (overrides.override_opacity_mask_clip || overrides.override_blend_mode ||
         overrides.override_shading_model || overrides.override_two_sided ||
         overrides.override_thin_surface || overrides.override_dithered_lod)) {
        return invalid("Legacy base-property override payload requires bHasPropertyOverrides",
                       section);
    }
    BinaryWriter writer(swapped);
    writer.write_bool32(overrides.override_base_properties_deprecated);
    writer.write_bool32(overrides.has_property_overrides);
    if (overrides.has_property_overrides) {
        writer.write_u8(overrides.override_opacity_mask_clip ? 1U : 0U);
        writer.write_f32(overrides.opacity_mask_clip);
        if (gates.legacy_instance_base_property_phase2) {
            writer.write_u8(overrides.override_blend_mode ? 1U : 0U);
            writer.write_u8(overrides.blend_mode);
            writer.write_u8(overrides.override_shading_model ? 1U : 0U);
            writer.write_u8(overrides.shading_model);
            writer.write_u8(overrides.override_two_sided ? 1U : 0U);
            writer.write_u8(overrides.two_sided ? 1U : 0U);
        }
        if (gates.ue5main_base_property_overrides_thin_surface) {
            writer.write_u8(overrides.override_thin_surface ? 1U : 0U);
            writer.write_u8(overrides.thin_surface ? 1U : 0U);
        }
        if (gates.legacy_instance_dithered_lod) {
            writer.write_u8(overrides.override_dithered_lod ? 1U : 0U);
            writer.write_u8(overrides.dithered_lod ? 1U : 0U);
        }
    }
    return writer.take_bytes();
}

ValueResult<StaticSwitchParameter>
decode_material_static_switch_parameter(bool swapped, std::span<const std::uint8_t> bytes,
                                        bool has_parameter_info_gate, const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticSwitchParameter result;
    if (has_parameter_info_gate) {
        ValueResult<MaterialParameterInfo> info = read_parameter_info(reader, section);
        if (!info) {
            return std::unexpected(info.error());
        }
        result.parameter_info = *info;
    } else {
        ValueResult<NameRef> name =
            read_name_ref(reader, section, "Static switch parameter name is truncated");
        if (!name) {
            return std::unexpected(name.error());
        }
        result.has_legacy_name = true;
        result.legacy_name = *name;
    }
    ValueResult<bool> value = read_bool32(reader, "Static switch Value bool is invalid", section);
    if (!value) {
        return std::unexpected(value.error());
    }
    ValueResult<bool> override_value =
        read_bool32(reader, "Static switch bOverride bool is invalid", section);
    if (!override_value) {
        return std::unexpected(override_value.error());
    }
    ValueResult<Guid> guid = read_guid(reader, section);
    if (!guid) {
        return std::unexpected(guid.error());
    }
    result.value = *value;
    result.override_value = *override_value;
    result.expression_guid = *guid;
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_material_static_switch_parameter(bool swapped, const StaticSwitchParameter& parameter,
                                        bool has_parameter_info_gate, const char* section) {
    BinaryWriter writer(swapped);
    if (has_parameter_info_gate) {
        write_parameter_info(writer, parameter.parameter_info);
    } else {
        if (!parameter.has_legacy_name && (parameter.parameter_info.name.index != 0 ||
                                           parameter.parameter_info.name.number != 0)) {
            return invalid("Legacy static switch parameter requires a legacy parameter name",
                           section);
        }
        writer.write_name_ref(parameter.has_legacy_name ? parameter.legacy_name
                                                        : parameter.parameter_info.name);
    }
    writer.write_bool32(parameter.value);
    writer.write_bool32(parameter.override_value);
    writer.write_guid(parameter.expression_guid);
    return writer.take_bytes();
}

ValueResult<StaticComponentMaskParameter>
decode_material_static_component_mask_parameter(bool swapped, std::span<const std::uint8_t> bytes,
                                                bool has_parameter_info_gate, const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticComponentMaskParameter result;
    if (has_parameter_info_gate) {
        ValueResult<MaterialParameterInfo> info = read_parameter_info(reader, section);
        if (!info) {
            return std::unexpected(info.error());
        }
        result.parameter_info = *info;
    } else {
        ValueResult<NameRef> name =
            read_name_ref(reader, section, "Static component mask name is truncated");
        if (!name) {
            return std::unexpected(name.error());
        }
        result.has_legacy_name = true;
        result.legacy_name = *name;
    }
    bool* const fields[] = {&result.r, &result.g, &result.b, &result.a};
    for (bool* field : fields) {
        ValueResult<bool> value =
            read_bool32(reader, "Static component mask component bool is invalid", section);
        if (!value) {
            return std::unexpected(value.error());
        }
        *field = *value;
    }
    ValueResult<bool> override_value =
        read_bool32(reader, "Static component mask bOverride bool is invalid", section);
    if (!override_value) {
        return std::unexpected(override_value.error());
    }
    ValueResult<Guid> guid = read_guid(reader, section);
    if (!guid) {
        return std::unexpected(guid.error());
    }
    result.override_value = *override_value;
    result.expression_guid = *guid;
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_material_static_component_mask_parameter(bool swapped,
                                                const StaticComponentMaskParameter& parameter,
                                                bool has_parameter_info_gate, const char* section) {
    BinaryWriter writer(swapped);
    if (has_parameter_info_gate) {
        write_parameter_info(writer, parameter.parameter_info);
    } else {
        if (!parameter.has_legacy_name && (parameter.parameter_info.name.index != 0 ||
                                           parameter.parameter_info.name.number != 0)) {
            return invalid("Legacy component mask parameter requires a legacy parameter name",
                           section);
        }
        writer.write_name_ref(parameter.has_legacy_name ? parameter.legacy_name
                                                        : parameter.parameter_info.name);
    }
    writer.write_bool32(parameter.r);
    writer.write_bool32(parameter.g);
    writer.write_bool32(parameter.b);
    writer.write_bool32(parameter.a);
    writer.write_bool32(parameter.override_value);
    writer.write_guid(parameter.expression_guid);
    return writer.take_bytes();
}

ValueResult<StaticTerrainLayerWeightParameter>
decode_material_static_terrain_layer_weight_parameter(
    bool swapped, std::span<const std::uint8_t> bytes, bool rendering_has_parameter_info_gate,
    bool fortnite_terrain_weights_are_parameters_gate, bool fortnite_has_blend_type_gate,
    bool editor_only, const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticTerrainLayerWeightParameter result;
    if (!rendering_has_parameter_info_gate) {
        ValueResult<NameRef> name =
            read_name_ref(reader, section, "Terrain layer weight LayerName is truncated");
        if (!name) {
            return std::unexpected(name.error());
        }
        result.has_legacy_name = true;
        result.legacy_name = *name;
    } else if (!fortnite_terrain_weights_are_parameters_gate) {
        ValueResult<MaterialParameterInfo> info = read_parameter_info(reader, section);
        if (!info) {
            return std::unexpected(info.error());
        }
        result.has_parameter_info = true;
        result.parameter_info = *info;
    } else {
        ValueResult<NameRef> name =
            read_name_ref(reader, section, "Terrain layer weight LayerName is truncated");
        if (!name) {
            return std::unexpected(name.error());
        }
        result.has_legacy_name = true;
        result.legacy_name = *name;
    }
    if (fortnite_has_blend_type_gate) {
        ValueResult<bool> dummy =
            read_bool32(reader, "Terrain layer weight dummy blend bool is invalid", section);
        if (!dummy) {
            return std::unexpected(dummy.error());
        }
        result.has_dummy_blend_bool = true;
        result.dummy_blend_bool = *dummy;
    }
    if (!reader.read_i32(result.weightmap_index)) {
        return malformed("Terrain layer weight WeightmapIndex is truncated", section);
    }
    if (editor_only && !fortnite_terrain_weights_are_parameters_gate) {
        ValueResult<bool> override_value =
            read_bool32(reader, "Terrain layer weight legacy override bool is invalid", section);
        if (!override_value) {
            return std::unexpected(override_value.error());
        }
        result.has_legacy_override = true;
        result.override_value_deprecated = *override_value;
        ValueResult<Guid> guid = read_guid(reader, section);
        if (!guid) {
            return std::unexpected(guid.error());
        }
        result.dummy_guid = *guid;
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_material_static_terrain_layer_weight_parameter(
    bool swapped, const StaticTerrainLayerWeightParameter& parameter,
    bool rendering_has_parameter_info_gate, bool fortnite_terrain_weights_are_parameters_gate,
    bool fortnite_has_blend_type_gate, bool editor_only, const char* section) {
    BinaryWriter writer(swapped);
    if (!rendering_has_parameter_info_gate) {
        const NameRef name =
            parameter.has_legacy_name ? parameter.legacy_name : parameter.parameter_info.name;
        writer.write_name_ref(name);
    } else if (!fortnite_terrain_weights_are_parameters_gate) {
        if (!parameter.has_parameter_info) {
            return invalid("Terrain layer weight expects ParameterInfo for this version", section);
        }
        write_parameter_info(writer, parameter.parameter_info);
    } else {
        const NameRef name =
            parameter.has_legacy_name ? parameter.legacy_name : parameter.parameter_info.name;
        writer.write_name_ref(name);
    }
    if (fortnite_has_blend_type_gate) {
        writer.write_bool32(parameter.dummy_blend_bool);
    }
    writer.write_i32(parameter.weightmap_index);
    if (editor_only && !fortnite_terrain_weights_are_parameters_gate) {
        writer.write_bool32(parameter.override_value_deprecated);
        writer.write_guid(parameter.dummy_guid);
    }
    return writer.take_bytes();
}

ValueResult<StaticMaterialLayersParameter>
decode_material_static_material_layers_parameter(bool swapped, std::span<const std::uint8_t> bytes,
                                                 bool release_has_refactored_value_gate,
                                                 const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticMaterialLayersParameter result;
    ValueResult<MaterialParameterInfo> info = read_parameter_info(reader, section);
    if (!info) {
        return std::unexpected(info.error());
    }
    result.parameter_info = *info;
    ValueResult<bool> override_value =
        read_bool32(reader, "Static material layers bOverride bool is invalid", section);
    if (!override_value) {
        return std::unexpected(override_value.error());
    }
    result.override_value = *override_value;
    ValueResult<Guid> guid = read_guid(reader, section);
    if (!guid) {
        return std::unexpected(guid.error());
    }
    result.expression_guid = *guid;
    result.consumed = static_cast<std::size_t>(reader.position());
    if (release_has_refactored_value_gate) {
        result.has_legacy_value = true;
        result.legacy_value_offset = static_cast<std::uint64_t>(result.consumed);
    }
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_material_static_material_layers_parameter(
    bool swapped, const StaticMaterialLayersParameter& parameter,
    std::span<const std::uint8_t> legacy_value, bool release_has_refactored_value_gate,
    const char* section) {
    if (!release_has_refactored_value_gate && !legacy_value.empty()) {
        return invalid("Legacy material layers value supplied while refactor gate is clear",
                       section);
    }
    BinaryWriter writer(swapped);
    write_parameter_info(writer, parameter.parameter_info);
    writer.write_bool32(parameter.override_value);
    writer.write_guid(parameter.expression_guid);
    if (release_has_refactored_value_gate) {
        writer.write_bytes(legacy_value);
    }
    return writer.take_bytes();
}

ValueResult<MaterialNativeTailDecode>
decode_material_native_tail(bool swapped, std::span<const std::uint8_t> bytes,
                            const MaterialNativeGates& gates, const ParseLimits& limits,
                            const char* section) {
    MaterialNativeTailDecode result;
    if (gates.legacy_material_compile_outputs) {
        result.opaque_tail_offset = 0U;
        result.opaque_tail_size = bytes.size();
        return result;
    }
    ValueResult<MaterialShaderMapContainer> maps =
        decode_material_shader_map_container(swapped, bytes, limits, section);
    if (!maps) {
        return std::unexpected(maps.error());
    }
    result.has_shader_maps = true;
    result.shader_maps = std::move(*maps);
    std::size_t position = result.shader_maps.consumed;
    if (gates.legacy_interface_cached_data_window) {
        BinaryReader reader(bytes.subspan(position), swapped);
        ValueResult<bool> legacy =
            read_bool32(reader, "Legacy local cached-expression bool is invalid", section);
        if (!legacy) {
            return std::unexpected(legacy.error());
        }
        result.has_legacy_cached_bool = true;
        result.legacy_cached_bool = *legacy;
        position += static_cast<std::size_t>(reader.position());
        if (*legacy) {
            result.has_legacy_cached_payload = true;
            result.legacy_cached_payload_offset = position;
            result.consumed = position;
            result.opaque_tail_offset = position;
            result.opaque_tail_size = bytes.size() - position;
            return result;
        }
    }
    if (gates.rendering_nanite_force_usage) {
        BinaryReader reader(bytes.subspan(position), swapped);
        ValueResult<bool> force =
            read_bool32(reader, "bForceNaniteUsage bool is truncated or invalid", section);
        if (!force) {
            return std::unexpected(force.error());
        }
        result.has_force_nanite_usage = true;
        result.force_nanite_usage = *force;
        position += static_cast<std::size_t>(reader.position());
    }
    result.consumed = position;
    result.opaque_tail_offset = position;
    result.opaque_tail_size = bytes.size() - position;
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_material_native_tail(bool swapped, const MaterialNativeTailDecode& tail,
                            const MaterialNativeGates& gates, const ParseLimits& limits,
                            const char* section) {
    if (gates.legacy_material_compile_outputs) {
        return std::vector<std::uint8_t>{};
    }
    BinaryWriter writer(swapped);
    if (!tail.has_shader_maps) {
        writer.write_i32(0);
    } else {
        // Caller-supplied packed bytes are carried in shader_maps.resources; encode from them.
        std::vector<std::uint8_t> packed;
        for (const std::span<const std::uint8_t> resource : tail.shader_maps.resources) {
            packed.insert(packed.end(), resource.begin(), resource.end());
        }
        ValueResult<std::vector<std::uint8_t>> encoded = encode_material_shader_map_container(
            swapped, tail.shader_maps.names, tail.shader_maps.locations, packed, limits, section);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    if (gates.legacy_interface_cached_data_window) {
        if (tail.legacy_cached_bool) {
            return invalid("Legacy cached-expression payload encoding is not supported", section);
        }
        writer.write_bool32(false);
    }
    if (gates.rendering_nanite_force_usage) {
        writer.write_bool32(tail.force_nanite_usage);
    }
    return writer.take_bytes();
}

} // namespace libuasset
