// SPDX-License-Identifier: MPL-2.0

#include "property/native_struct_value_decode.h"

#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/versioning.h"
#include "property/native_struct_serializers.h"

namespace libuasset::value_detail {
namespace {

using libuasset::NativeStructKind;
using libuasset::NativeStructValue;

constexpr const char* GSection = "property-struct";

Error native_error(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), GSection);
}

ValueResult<std::uint32_t> add_field(DecodeState& state, std::uint32_t parent,
                                     std::string_view name) {
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, GValueKindNone, GValueRoleField, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const Status named = state.set_text(state.doc.nodes[*created].property_name_text, name);
    if (!named) {
        return std::unexpected(named.error());
    }
    state.attach_child(parent, *created);
    return *created;
}

Status add_int(DecodeState& state, std::uint32_t parent, std::string_view name, std::int32_t value,
               std::uint64_t offset, bool is_byte = false) {
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    if (is_byte) {
        decoded.kind = GValueKindUint8;
        decoded.numeric.kind = NumericKind::uint16;
        decoded.byte_value = static_cast<std::uint8_t>(value & 0xFF);
        const Status typed = state.set_type_text(*node, "ByteProperty");
        if (!typed) {
            return typed;
        }
    } else {
        decoded.kind = GValueKindInt32;
        decoded.numeric.kind = NumericKind::int32;
        decoded.numeric.value.i32 = value;
        const Status typed = state.set_type_text(*node, "IntProperty");
        if (!typed) {
            return typed;
        }
    }
    state.finish_value(*node, offset, 0U);
    return {};
}

Status add_uint(DecodeState& state, std::uint32_t parent, std::string_view name,
                std::uint32_t value, std::uint64_t offset) {
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.kind = GValueKindUint32;
    decoded.numeric.kind = NumericKind::uint32;
    decoded.numeric.value.u32 = value;
    const Status typed = state.set_type_text(*node, "UInt32Property");
    if (!typed) {
        return typed;
    }
    state.finish_value(*node, offset, 0U);
    return {};
}

Status add_bool(DecodeState& state, std::uint32_t parent, std::string_view name, bool value,
                std::uint64_t offset) {
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.kind = GValueKindBool;
    decoded.boolean = value ? 1U : 0U;
    const Status typed = state.set_type_text(*node, "BoolProperty");
    if (!typed) {
        return typed;
    }
    state.finish_value(*node, offset, 0U);
    return {};
}

Status add_float_bits(DecodeState& state, std::uint32_t parent, std::string_view name,
                      std::uint32_t bits, std::uint64_t offset) {
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.kind = GValueKindFloat;
    decoded.numeric.kind = NumericKind::float32;
    decoded.numeric.value.f32 = std::bit_cast<float>(bits);
    const Status typed = state.set_type_text(*node, "FloatProperty");
    if (!typed) {
        return typed;
    }
    state.finish_value(*node, offset, 0U);
    return {};
}

Status add_name(DecodeState& state, std::uint32_t parent, std::string_view name, NameRef ref,
                std::uint64_t offset) {
    if (!state.package.names.validate_reference(ref, state.limits)) {
        return std::unexpected(native_error(ErrorCategory::malformed_property,
                                            "Native struct name is outside the table"));
    }
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.kind = GValueKindName;
    decoded.name_ref = ref;
    decoded.has_name_ref = true;
    if (const ValueResult<std::string> text = state.package.names.resolve_utf8(ref); text) {
        const Status named = state.set_text(decoded.name_text, *text);
        if (!named) {
            return named;
        }
    }
    const Status typed = state.set_type_text(*node, "NameProperty");
    if (!typed) {
        return typed;
    }
    state.finish_value(*node, offset, 0U);
    return {};
}

Status add_object(DecodeState& state, std::uint32_t parent, std::string_view name,
                  std::int32_t package_index, std::uint64_t offset) {
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.kind = GValueKindObjectRef;
    decoded.package_index = package_index;
    decoded.has_package_index = true;
    const Status typed = state.set_type_text(*node, "ObjectProperty");
    if (!typed) {
        return typed;
    }
    state.finish_value(*node, offset, 0U);
    return {};
}

Status add_byte_array(DecodeState& state, std::uint32_t parent, std::string_view name,
                      std::span<const std::uint8_t> bytes, std::uint64_t offset) {
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.kind = GValueKindByteArray;
    decoded.element_count = bytes.size();
    decoded.array_index = 0;
    const Status typed = state.set_type_text(*node, "ArrayProperty");
    if (!typed) {
        return typed;
    }
    state.finish_value(*node, offset, bytes.size());
    return {};
}

ValueResult<std::uint32_t> add_map(DecodeState& state, std::uint32_t parent, std::string_view name,
                                   std::size_t count, std::uint64_t offset) {
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.kind = GValueKindMap;
    decoded.element_count = count;
    const Status typed = state.set_type_text(*node, "MapProperty");
    if (!typed) {
        return std::unexpected(typed.error());
    }
    state.finish_value(*node, offset, 0U);
    return *node;
}

ValueResult<std::uint32_t> add_pair(DecodeState& state, std::uint32_t map_node,
                                    std::uint64_t offset) {
    const ValueResult<std::uint32_t> pair =
        state.create_node(map_node, GValueKindMapPair, GValueRoleMapEntry, 0);
    if (!pair) {
        return std::unexpected(pair.error());
    }
    state.attach_child(map_node, *pair);
    state.finish_value(*pair, offset, 0U);
    return *pair;
}

Status add_scalar_value(DecodeState& state, std::uint32_t parent, std::string_view name,
                        NativeStructKind kind, std::uint64_t bits, std::uint64_t offset) {
    if (kind == NativeStructKind::per_platform_bool) {
        return add_bool(state, parent, name, bits != 0U, offset);
    }
    if (kind == NativeStructKind::per_platform_float ||
        kind == NativeStructKind::per_quality_level_float) {
        return add_float_bits(state, parent, name, static_cast<std::uint32_t>(bits), offset);
    }
    return add_int(state, parent, name, static_cast<std::int32_t>(bits), offset);
}

/** Resolves a FString child from the exact preserved wire span. */
Status add_fstring(DecodeState& state, std::uint32_t parent, std::string_view name,
                   std::span<const std::uint8_t> wire, std::uint64_t offset) {
    if (wire.empty()) {
        return std::unexpected(
            native_error(ErrorCategory::malformed_property, "Font filename wire is missing"));
    }
    BinaryReader text_reader(wire, state.byte_swapped);
    const ValueResult<FString> text = text_reader.read_fstring(state.limits);
    if (!text) {
        return std::unexpected(
            native_error(ErrorCategory::malformed_property, "Invalid FString wire bytes"));
    }
    const ValueResult<std::uint32_t> node = add_field(state, parent, name);
    if (!node) {
        return std::unexpected(node.error());
    }
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.kind = GValueKindFstring;
    const std::string utf8 = text->to_utf8();
    const Status stored = state.set_text(decoded.string_text, utf8);
    if (!stored) {
        return stored;
    }
    decoded.string_units = text->stored_character_units();
    decoded.string_form = text->is_wide() ? GValueStringFormUtf16
                                          : (text->encoded_as_zero_length ? GValueStringFormEmpty
                                                                          : GValueStringFormAnsi);
    const Status typed = state.set_type_text(*node, "StrProperty");
    if (!typed) {
        return typed;
    }
    state.finish_value(*node, offset, wire.size());
    return {};
}

/** Materializes the per-kind documented fields under one struct node. */
Status materialize_fields(DecodeState& state, std::uint32_t node, const NativeStructValue& value,
                          std::uint64_t base_offset) {
    switch (value.kind) {
    case NativeStructKind::instanced_struct:
        if (const Status s = add_object(state, node, "ScriptStruct", value.object_ref, base_offset);
            !s) {
            return s;
        }
        if (const Status s = add_int(state, node, "SerialSize", value.serial_size, base_offset);
            !s) {
            return s;
        }
        return add_byte_array(state, node, "Payload", value.payload, base_offset);
    case NativeStructKind::instanced_struct_container: {
        if (const Status s =
                add_int(state, node, "Version", value.byte_values[0], base_offset, true);
            !s) {
            return s;
        }
        if (const Status s = add_int(state, node, "NumItemsSerialized",
                                     static_cast<std::int32_t>(value.entries.size()), base_offset);
            !s) {
            return s;
        }
        for (const libuasset::NativeStructEntry& entry : value.entries) {
            const ValueResult<std::uint32_t> item = add_field(state, node, "Item");
            if (!item) {
                return std::unexpected(item.error());
            }
            if (const Status s =
                    add_object(state, *item, "ScriptStruct", entry.int_key, base_offset);
                !s) {
                return s;
            }
            if (const Status s =
                    add_int(state, *item, "SerialSize", entry.serial_size, base_offset);
                !s) {
                return s;
            }
            if (const Status s =
                    add_byte_array(state, *item, "Payload", entry.payload, base_offset);
                !s) {
                return s;
            }
        }
        return {};
    }
    case NativeStructKind::per_platform_int:
    case NativeStructKind::per_platform_float:
    case NativeStructKind::per_platform_bool: {
        if (const Status s = add_bool(state, node, "bCooked", value.cooked, base_offset); !s) {
            return s;
        }
        if (const Status s = add_scalar_value(state, node, "Default", value.kind,
                                              value.default_bits, base_offset);
            !s) {
            return s;
        }
        if (value.cooked) {
            return {};
        }
        const ValueResult<std::uint32_t> map =
            add_map(state, node, "PerPlatform", value.entries.size(), base_offset);
        if (!map) {
            return std::unexpected(map.error());
        }
        for (const libuasset::NativeStructEntry& entry : value.entries) {
            const ValueResult<std::uint32_t> pair = add_pair(state, *map, base_offset);
            if (!pair) {
                return std::unexpected(pair.error());
            }
            if (const Status s = add_name(state, *pair, "Key", entry.name_key, base_offset); !s) {
                return s;
            }
            if (const Status s = add_scalar_value(state, *pair, "Value", value.kind,
                                                  entry.value_bits, base_offset);
                !s) {
                return s;
            }
        }
        return {};
    }
    case NativeStructKind::per_platform_frame_rate: {
        if (const Status s = add_bool(state, node, "bCooked", value.cooked, base_offset); !s) {
            return s;
        }
        if (const Status s = add_uint(state, node, "Numerator",
                                      static_cast<std::uint32_t>(value.default_bits), base_offset);
            !s) {
            return s;
        }
        if (const Status s =
                add_uint(state, node, "Denominator",
                         static_cast<std::uint32_t>(value.default_bits >> 32U), base_offset);
            !s) {
            return s;
        }
        if (value.cooked) {
            return {};
        }
        const ValueResult<std::uint32_t> map =
            add_map(state, node, "PerPlatform", value.entries.size(), base_offset);
        if (!map) {
            return std::unexpected(map.error());
        }
        for (const libuasset::NativeStructEntry& entry : value.entries) {
            const ValueResult<std::uint32_t> pair = add_pair(state, *map, base_offset);
            if (!pair) {
                return std::unexpected(pair.error());
            }
            if (const Status s = add_name(state, *pair, "Key", entry.name_key, base_offset); !s) {
                return s;
            }
            const std::string value_name = "Value";
            if (const Status s =
                    add_uint(state, *pair, value_name, static_cast<std::uint32_t>(entry.value_bits),
                             base_offset);
                !s) {
                return s;
            }
            if (const Status s =
                    add_uint(state, *pair, "Denominator",
                             static_cast<std::uint32_t>(entry.value_bits >> 32U), base_offset);
                !s) {
                return s;
            }
        }
        return {};
    }
    case NativeStructKind::per_quality_level_int:
    case NativeStructKind::per_quality_level_float: {
        if (const Status s = add_bool(state, node, "bCooked", value.cooked, base_offset); !s) {
            return s;
        }
        if (const Status s = add_scalar_value(state, node, "Default", value.kind,
                                              value.default_bits, base_offset);
            !s) {
            return s;
        }
        const ValueResult<std::uint32_t> map =
            add_map(state, node, "PerQuality", value.entries.size(), base_offset);
        if (!map) {
            return std::unexpected(map.error());
        }
        for (const libuasset::NativeStructEntry& entry : value.entries) {
            const ValueResult<std::uint32_t> pair = add_pair(state, *map, base_offset);
            if (!pair) {
                return std::unexpected(pair.error());
            }
            if (const Status s = add_int(state, *pair, "Key", entry.int_key, base_offset); !s) {
                return s;
            }
            if (const Status s = add_scalar_value(state, *pair, "Value", value.kind,
                                                  entry.value_bits, base_offset);
                !s) {
                return s;
            }
        }
        return {};
    }
    case NativeStructKind::compressed_rich_curve:
        if (const Status s =
                add_int(state, node, "CompressionFormat", value.byte_values[0], base_offset, true);
            !s) {
            return s;
        }
        if (const Status s = add_int(state, node, "KeyTimeCompressionFormat", value.byte_values[1],
                                     base_offset, true);
            !s) {
            return s;
        }
        if (const Status s =
                add_int(state, node, "PreInfinityExtrap", value.byte_values[2], base_offset, true);
            !s) {
            return s;
        }
        if (const Status s =
                add_int(state, node, "PostInfinityExtrap", value.byte_values[3], base_offset, true);
            !s) {
            return s;
        }
        if (const Status s =
                add_int(state, node, "NumKeysOrConstant", value.int_values[0], base_offset);
            !s) {
            return s;
        }
        if (const Status s = add_int(state, node, "NumBytes",
                                     static_cast<std::int32_t>(value.payload.size()), base_offset);
            !s) {
            return s;
        }
        return add_byte_array(state, node, "Bytes", value.payload, base_offset);
    case NativeStructKind::nav_agent_selector:
        return add_uint(state, node, "PackedBits", static_cast<std::uint32_t>(value.default_bits),
                        base_offset);
    case NativeStructKind::dataflow_image:
        if (const Status s = add_int(state, node, "SizeX", value.int_values[0], base_offset); !s) {
            return s;
        }
        if (const Status s = add_int(state, node, "SizeY", value.int_values[1], base_offset); !s) {
            return s;
        }
        if (const Status s = add_int(state, node, "NumSlices", value.int_values[2], base_offset);
            !s) {
            return s;
        }
        if (const Status s =
                add_int(state, node, "FormatAsInt", value.byte_values[0], base_offset, true);
            !s) {
            return s;
        }
        if (const Status s =
                add_int(state, node, "GammaSpaceAsInt", value.byte_values[1], base_offset, true);
            !s) {
            return s;
        }
        return add_byte_array(state, node, "RawData", value.payload, base_offset);
    case NativeStructKind::expression_input:
    case NativeStructKind::color_material_input:
    case NativeStructKind::scalar_material_input:
    case NativeStructKind::shading_model_material_input:
    case NativeStructKind::substrate_material_input:
    case NativeStructKind::vector_material_input:
    case NativeStructKind::vector2_material_input:
    case NativeStructKind::material_attributes_input: {
        if (const Status s = add_object(state, node, "Expression", value.object_ref, base_offset);
            !s) {
            return s;
        }
        if (const Status s = add_int(state, node, "OutputIndex", value.int_values[0], base_offset);
            !s) {
            return s;
        }
        if ((value.flags & 2U) != 0U) {
            BinaryReader legacy_reader(value.payload, state.byte_swapped);
            const ValueResult<FString> legacy_text = legacy_reader.read_fstring(state.limits);
            if (!legacy_text || !legacy_reader.at_end()) {
                return std::unexpected(
                    native_error(ErrorCategory::malformed_property,
                                 "Legacy material input InputName FString is invalid"));
            }
            const std::string utf8 = legacy_text->to_utf8();
            std::optional<NameRef> resolved;
            for (std::size_t index = 0U; index < state.package.names.size(); ++index) {
                const std::string name_text = state.package.names[index].name.to_utf8();
                if (name_text == utf8 ||
                    (name_text.size() == utf8.size() + 2U &&
                     name_text.compare(0U, utf8.size(), utf8) == 0U && name_text.ends_with("_0"))) {
                    resolved = NameRef{static_cast<std::int32_t>(index), 0};
                    break;
                }
            }
            if (resolved) {
                if (const Status s = add_name(state, node, "InputName", *resolved, base_offset);
                    !s) {
                    return s;
                }
            } else if (const ValueResult<std::uint32_t> input_node =
                           add_field(state, node, "InputName");
                       !input_node) {
                return std::unexpected(input_node.error());
            } else {
                DecodedValueNode& decoded = state.doc.nodes[*input_node];
                decoded.kind = GValueKindName;
                const Status named = state.set_text(decoded.name_text, utf8);
                if (!named) {
                    return named;
                }
                const Status typed = state.set_type_text(*input_node, "NameProperty");
                if (!typed) {
                    return typed;
                }
                state.finish_value(*input_node, base_offset, 0U);
            }
        } else if (const Status s =
                       add_name(state, node, "InputName", value.name_value, base_offset);
                   !s) {
            return s;
        }
        constexpr const char* GMaskNames[5] = {"Mask", "MaskR", "MaskG", "MaskB", "MaskA"};
        for (std::size_t index = 0; index < 5U; ++index) {
            if (const Status s = add_int(state, node, GMaskNames[index],
                                         value.int_values[1U + index], base_offset);
                !s) {
                return s;
            }
        }
        if (value.kind == NativeStructKind::material_attributes_input ||
            value.kind == NativeStructKind::expression_input) {
            return {};
        }
        if (const Status s =
                add_bool(state, node, "bUseConstantValue", value.byte_values[0] != 0U, base_offset);
            !s) {
            return s;
        }
        switch (value.kind) {
        case NativeStructKind::color_material_input:
            if ((value.flags & 1U) != 0U) {
                return add_uint(state, node, "Color",
                                static_cast<std::uint32_t>(value.default_bits), base_offset);
            }
            for (std::size_t index = 0; index < 4U; ++index) {
                constexpr const char* GRgba[4] = {"R", "G", "B", "A"};
                if (const Status s = add_float_bits(state, node, GRgba[index],
                                                    value.float_bits[index], base_offset);
                    !s) {
                    return s;
                }
            }
            return {};
        case NativeStructKind::scalar_material_input:
            return add_float_bits(state, node, "Constant", value.float_bits[0], base_offset);
        case NativeStructKind::shading_model_material_input:
            return add_uint(state, node, "Constant", static_cast<std::uint32_t>(value.default_bits),
                            base_offset);
        case NativeStructKind::substrate_material_input:
            return add_uint(state, node, "Constant", static_cast<std::uint32_t>(value.default_bits),
                            base_offset);
        case NativeStructKind::vector_material_input: {
            constexpr const char* GLanes[3] = {"X", "Y", "Z"};
            for (std::size_t index = 0; index < 3U; ++index) {
                if (const Status s = add_float_bits(state, node, GLanes[index],
                                                    value.float_bits[index], base_offset);
                    !s) {
                    return s;
                }
            }
            return {};
        }
        case NativeStructKind::vector2_material_input: {
            constexpr const char* GLanes[2] = {"X", "Y"};
            for (std::size_t index = 0; index < 2U; ++index) {
                if (const Status s = add_float_bits(state, node, GLanes[index],
                                                    value.float_bits[index], base_offset);
                    !s) {
                    return s;
                }
            }
            return {};
        }
        default:
            return {};
        }
    }
    case NativeStructKind::font_data:
        if (const Status s = add_bool(state, node, "bIsCooked", value.cooked, base_offset); !s) {
            return s;
        }
        if (value.cooked) {
            if (const Status s =
                    add_object(state, node, "FontFaceAsset", value.object_ref, base_offset);
                !s) {
                return s;
            }
            if (value.object_ref == 0) {
                if (const Status s =
                        add_fstring(state, node, "FontFilename", value.text_wire, base_offset);
                    !s) {
                    return s;
                }
            }
            if (const Status s =
                    add_int(state, node, "Hinting", value.byte_values[1], base_offset, true);
                !s) {
                return s;
            }
            if (const Status s =
                    add_int(state, node, "LoadingPolicy", value.byte_values[2], base_offset, true);
                !s) {
                return s;
            }
        }
        return add_int(state, node, "SubFaceIndex", value.int_values[0], base_offset);
    case NativeStructKind::movie_scene_segment_identifier:
        return add_int(state, node, "IdentifierIndex", value.int_values[0], base_offset);
    case NativeStructKind::movie_scene_sequence_id:
        return add_uint(state, node, "Value", static_cast<std::uint32_t>(value.default_bits),
                        base_offset);
    case NativeStructKind::movie_scene_numeric_variant:
        if (const Status s = add_int(state, node, "Type", value.byte_values[0], base_offset, true);
            !s) {
            return s;
        }
        if (value.byte_values[0] == 0U) {
            return add_object(state, node, "Getter", value.object_ref, base_offset);
        }
        return add_byte_array(state, node, "Payload", value.payload, base_offset);
    default:
        // Plugin native kinds preserve their exact wire bytes on the struct node;
        // detailed semantic access is exposed by the native-struct C API.
        return {};
    case NativeStructKind::none:
        return std::unexpected(native_error(ErrorCategory::unsupported_operation,
                                            "Native struct serializer kind is unresolved"));
    }
    return {};
}

} // namespace

ValueResult<std::uint32_t>
decode_native_struct_serializer_value(DecodeState& state, BinaryReader& reader,
                                      std::uint64_t base_offset, std::string_view struct_name,
                                      std::uint32_t parent, std::uint32_t role, std::size_t depth) {
    (void)depth;
    const std::optional<NativeStructKind> kind = native_struct_kind(struct_name);
    if (!kind) {
        return std::unexpected(native_error(ErrorCategory::unsupported_operation,
                                            "Native struct codec is unavailable"));
    }
    libuasset::NativeStructFormat format{};
    format.kind = *kind;
    format.ue4 = state.versions.ue4();
    format.ue5 = state.versions.ue5();
    format.swapped = state.byte_swapped;
    format.archive.legacy_color_material_input = *kind == NativeStructKind::color_material_input &&
                                                 !state.versions.fortnite_main_at_least(171);
    format.core_material_input_native =
        state.versions.core_at_least(custom_version::kCoreMaterialInputNativeSerialize);
    format.framework_pins_store_fname = state.versions.custom_at_least(
        kFrameworkObjectVersionKey, custom_version::kFrameworkPinsStoreFName);
    const std::uint64_t position = reader.position();
    if (reader.data() == nullptr) {
        return std::unexpected(native_error(ErrorCategory::unsupported_operation,
                                            "Native struct requires contiguous bytes"));
    }
    const std::span<const std::uint8_t> wire(reader.data() + position,
                                             static_cast<std::size_t>(reader.remaining()));
    ValueResult<NativeStructValue> decoded = decode_native_struct(format, wire, state.limits);
    if (!decoded) {
        Error error = decoded.error();
        if (error.category == ErrorCategory::malformed_structure) {
            error.category = ErrorCategory::malformed_property;
        }
        error.section = GSection;
        return std::unexpected(std::move(error));
    }
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, GValueKindStruct, role, GValueFlagBinaryOrNative);
    if (!created) {
        return std::unexpected(created.error());
    }
    const std::uint32_t node = *created;
    const Status named = state.set_text(state.doc.nodes[node].name_text, struct_name);
    if (!named) {
        return std::unexpected(named.error());
    }
    const Status fields = materialize_fields(state, node, *decoded, base_offset);
    if (!fields) {
        return std::unexpected(fields.error());
    }
    const Status skipped = reader.skip(decoded->consumed);
    if (!skipped) {
        return std::unexpected(
            native_error(ErrorCategory::malformed_property, "Native struct skip failed"));
    }
    state.finish_value(node, base_offset, decoded->consumed);
    return node;
}

} // namespace libuasset::value_detail
