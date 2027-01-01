// SPDX-License-Identifier: MPL-2.0

#include "property/property_values_detail.h"

#include "property/known_tagged_struct_value.h"
#include "property/native_struct_serializers.h"
#include "property/native_struct_value_decode.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "core/numeric_types.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GStructSection = "property-struct";
constexpr std::string_view GCoreOwner = "/Script/CoreUObject";
constexpr std::size_t GMaxStructNameBytes = 128U;
constexpr std::string_view GTextStructName = "Text";
constexpr std::string_view GFTextStructName = "FText";
constexpr std::string_view GSoftClassStructName = "SoftClassPath";
constexpr std::size_t GGuidWordCount = 4U;
constexpr std::size_t GGuidWordBytes = 4U;

/** Builds a struct diagnostic with structured path and limit context. */
Error struct_error(ErrorCategory category, std::string message, std::uint64_t offset,
                   std::string path, std::string limit) {
    return make_error(category, std::move(message), GStructSection, offset, std::move(path),
                      std::move(limit));
}

/** Native core structure layouts with reliable field-order evidence. */
enum class NativeKind {
    none,
    vector,
    vector3f,
    vector2d,
    vector2f,
    vector4,
    vector4f,
    quat,
    quat4f,
    rotator,
    rotator3f,
    matrix,
    matrix44f,
    color,
    linear_color,
    box,
    box3f,
    int_point,
    int_vector,
    int_vector4,
    guid,
    datetime,
    timespan,
    frame_number,
    plane,
    plane4f,
    two_vectors,
    sphere,
    sphere3f,
    ray,
    ray3f
};

/** Maps an exact stock struct name to its native layout kind. */
NativeKind native_kind(std::string_view name) noexcept {
    struct Entry {
        std::string_view name;
        NativeKind kind;
    };
    static constexpr Entry GEntries[] = {{"Vector", NativeKind::vector},
                                         {"FVector", NativeKind::vector},
                                         {"Vector3d", NativeKind::vector},
                                         {"FVector3d", NativeKind::vector},
                                         {"Vector3f", NativeKind::vector3f},
                                         {"FVector3f", NativeKind::vector3f},
                                         {"Vector2D", NativeKind::vector2d},
                                         {"FVector2D", NativeKind::vector2d},
                                         {"Vector2d", NativeKind::vector2d},
                                         {"FVector2d", NativeKind::vector2d},
                                         {"Vector2f", NativeKind::vector2f},
                                         {"FVector2f", NativeKind::vector2f},
                                         {"Vector4", NativeKind::vector4},
                                         {"FVector4", NativeKind::vector4},
                                         {"Vector4d", NativeKind::vector4},
                                         {"FVector4d", NativeKind::vector4},
                                         {"Vector4f", NativeKind::vector4f},
                                         {"FVector4f", NativeKind::vector4f},
                                         {"Quat", NativeKind::quat},
                                         {"FQuat", NativeKind::quat},
                                         {"Quat4d", NativeKind::quat},
                                         {"FQuat4d", NativeKind::quat},
                                         {"Quat4f", NativeKind::quat4f},
                                         {"FQuat4f", NativeKind::quat4f},
                                         {"Rotator", NativeKind::rotator},
                                         {"FRotator", NativeKind::rotator},
                                         {"Rotator3d", NativeKind::rotator},
                                         {"FRotator3d", NativeKind::rotator},
                                         {"Rotator3f", NativeKind::rotator3f},
                                         {"FRotator3f", NativeKind::rotator3f},
                                         {"Matrix", NativeKind::matrix},
                                         {"FMatrix", NativeKind::matrix},
                                         {"Matrix44d", NativeKind::matrix},
                                         {"FMatrix44d", NativeKind::matrix},
                                         {"Matrix44f", NativeKind::matrix44f},
                                         {"FMatrix44f", NativeKind::matrix44f},
                                         {"Color", NativeKind::color},
                                         {"FColor", NativeKind::color},
                                         {"LinearColor", NativeKind::linear_color},
                                         {"FLinearColor", NativeKind::linear_color},
                                         {"Box", NativeKind::box},
                                         {"FBox", NativeKind::box},
                                         {"Box3d", NativeKind::box},
                                         {"FBox3d", NativeKind::box},
                                         {"Box3f", NativeKind::box3f},
                                         {"FBox3f", NativeKind::box3f},
                                         {"IntPoint", NativeKind::int_point},
                                         {"FIntPoint", NativeKind::int_point},
                                         {"IntVector", NativeKind::int_vector},
                                         {"FIntVector", NativeKind::int_vector},
                                         {"IntVector4", NativeKind::int_vector4},
                                         {"FIntVector4", NativeKind::int_vector4},
                                         {"Guid", NativeKind::guid},
                                         {"FGuid", NativeKind::guid},
                                         {"DateTime", NativeKind::datetime},
                                         {"FDateTime", NativeKind::datetime},
                                         {"Timespan", NativeKind::timespan},
                                         {"FTimespan", NativeKind::timespan},
                                         {"FrameNumber", NativeKind::frame_number},
                                         {"FFrameNumber", NativeKind::frame_number},
                                         {"Plane", NativeKind::plane},
                                         {"FPlane", NativeKind::plane},
                                         {"Plane4d", NativeKind::plane},
                                         {"FPlane4d", NativeKind::plane},
                                         {"Plane4f", NativeKind::plane4f},
                                         {"FPlane4f", NativeKind::plane4f},
                                         {"TwoVectors", NativeKind::two_vectors},
                                         {"FTwoVectors", NativeKind::two_vectors},
                                         {"Sphere", NativeKind::sphere},
                                         {"FSphere", NativeKind::sphere},
                                         {"Sphere3d", NativeKind::sphere},
                                         {"FSphere3d", NativeKind::sphere},
                                         {"Sphere3f", NativeKind::sphere3f},
                                         {"FSphere3f", NativeKind::sphere3f},
                                         {"Ray", NativeKind::ray},
                                         {"FRay", NativeKind::ray},
                                         {"Ray3d", NativeKind::ray},
                                         {"FRay3d", NativeKind::ray},
                                         {"Ray3f", NativeKind::ray3f},
                                         {"FRay3f", NativeKind::ray3f}};
    for (const Entry& entry : GEntries) {
        if (entry.name == name) {
            return entry.kind;
        }
    }
    return NativeKind::none;
}

/** True for core struct names whose serialization is tagged-only or special. */
bool known_tagged_struct(std::string_view name) noexcept {
    struct Entry {
        std::string_view name;
    };
    static constexpr Entry GEntries[] = {{"Transform"},
                                         {"FTransform"},
                                         {"Transform3f"},
                                         {"FTransform3f"},
                                         {"Box2D"},
                                         {"FBox2D"},
                                         {"Box2f"},
                                         {"FBox2f"},
                                         {"BoxSphereBounds"},
                                         {"FBoxSphereBounds"},
                                         {"BoxSphereBounds3f"},
                                         {"FBoxSphereBounds3f"},
                                         {"TopLevelAssetPath"},
                                         {"FTopLevelAssetPath"},
                                         {"FrameRate"},
                                         {"FFrameRate"},
                                         {"FrameTime"},
                                         {"FFrameTime"},
                                         {"QualifiedFrameTime"},
                                         {"FQualifiedFrameTime"},
                                         {"Timecode"},
                                         {"FTimecode"},
                                         {"RandomStream"},
                                         {"FRandomStream"},
                                         {"OrientedBox"},
                                         {"FOrientedBox"},
                                         {"SoftObjectPath"},
                                         {"FSoftObjectPath"}};
    for (const Entry& entry : GEntries) {
        if (entry.name == name) {
            return true;
        }
    }
    return false;
}

/** Creates a leaf type descriptor by name. */
PropertyTypeSpec leaf_type(std::string_view name) {
    PropertyTypeSpec type;
    type.name = name;
    return type;
}

/** Decodes and attaches one named scalar leaf field. */
Status decode_native_scalar_field(DecodeState& state, BinaryReader& reader,
                                  std::uint64_t base_offset, std::uint32_t parent,
                                  std::string_view field_name, std::string_view type_name,
                                  std::size_t depth) {
    const PropertyTypeSpec type = leaf_type(type_name);
    const ValueResult<std::uint32_t> node = decode_typed_value(
        state, reader, base_offset, type, parent, GValueRoleField, depth + 1U, true, nullptr);
    if (!node) {
        return std::unexpected(node.error());
    }
    const Status named = state.set_text(state.doc.nodes[*node].property_name_text, field_name);
    if (!named) {
        return std::unexpected(named.error());
    }
    state.attach_child(parent, *node);
    return {};
}

/** Decodes pre-LWC stored float bytes as one semantic double child. */
Status decode_prelwc_double_field(DecodeState& state, BinaryReader& reader,
                                  std::uint64_t base_offset, std::uint32_t parent,
                                  std::string_view field_name, std::size_t depth) {
    const PropertyTypeSpec type = leaf_type("FloatProperty");
    const ValueResult<std::uint32_t> node = decode_typed_value(
        state, reader, base_offset, type, parent, GValueRoleField, depth + 1U, true, nullptr);
    if (!node) {
        return std::unexpected(node.error());
    }
    const Status named = state.set_text(state.doc.nodes[*node].property_name_text, field_name);
    if (!named) {
        return std::unexpected(named.error());
    }
    state.attach_child(parent, *node);
    DecodedValueNode& decoded = state.doc.nodes[*node];
    decoded.numeric.kind = NumericKind::float64;
    decoded.numeric.value.f64 = static_cast<double>(decoded.numeric.value.f32);
    decoded.kind = GValueKindDouble;
    decoded.flags |= GValueFlagConverted;
    const Status typed = state.set_type_text(*node, "DoubleProperty");
    if (!typed) {
        return std::unexpected(typed.error());
    }
    return {};
}

/** Decodes one named floating component using the stored width and LWC semantics. */
Status decode_native_float_field(DecodeState& state, BinaryReader& reader,
                                 std::uint64_t base_offset, std::uint32_t parent,
                                 std::string_view field_name, bool double_variant, bool lwc,
                                 std::size_t depth) {
    if (double_variant && !lwc) {
        return decode_prelwc_double_field(state, reader, base_offset, parent, field_name, depth);
    }
    return decode_native_scalar_field(state, reader, base_offset, parent, field_name,
                                      double_variant ? "DoubleProperty" : "FloatProperty", depth);
}

/** Creates and attaches a named nested native struct node. */
ValueResult<std::uint32_t> create_native_child(DecodeState& state, std::uint32_t parent,
                                               std::string_view field_name,
                                               std::string_view type_name) {
    const ValueResult<std::uint32_t> node =
        state.create_node(parent, GValueKindStruct, GValueRoleField, GValueFlagBinaryOrNative);
    if (!node) {
        return std::unexpected(node.error());
    }
    Status status = state.set_text(state.doc.nodes[*node].property_name_text, field_name);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = state.set_type_text(*node, type_name);
    if (!status) {
        return std::unexpected(status.error());
    }
    state.attach_child(parent, *node);
    return *node;
}

/** Decodes a vector-like field sequence into an existing struct node. */
Status decode_component_sequence(DecodeState& state, BinaryReader& reader,
                                 std::uint64_t base_offset, std::uint32_t parent,
                                 const std::array<std::string_view, 4>& names, std::size_t count,
                                 bool double_variant, bool lwc, std::size_t depth) {
    for (std::size_t index = 0; index < count; ++index) {
        const Status field = decode_native_float_field(state, reader, base_offset, parent,
                                                       names[index], double_variant, lwc, depth);
        if (!field) {
            return field;
        }
    }
    return {};
}

/** Decodes a nested vector or quaternion struct field. */
Status decode_nested_vector(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                            std::uint32_t parent, std::string_view field_name, std::size_t count,
                            bool double_variant, bool lwc, std::size_t depth) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> child =
        create_native_child(state, parent, field_name, "Vector");
    if (!child) {
        return std::unexpected(child.error());
    }
    const std::array<std::string_view, 4> names = {"X", "Y", "Z", "W"};
    const Status status = decode_component_sequence(state, reader, base_offset, *child, names,
                                                    count, double_variant, lwc, depth);
    if (!status) {
        return status;
    }
    state.finish_value(*child, start, base_offset + reader.position() - start);
    return {};
}

/** Decodes one native core structure with exact LWC-selected widths. */
ValueResult<std::uint32_t> decode_native_structure(DecodeState& state, BinaryReader& reader,
                                                   std::uint64_t base_offset, NativeKind kind,
                                                   std::string_view struct_name,
                                                   std::uint32_t parent, std::uint32_t role,
                                                   std::size_t depth) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, GValueKindStruct, role, GValueFlagBinaryOrNative);
    if (!created) {
        return std::unexpected(created.error());
    }
    const std::uint32_t node = *created;
    Status status = state.set_text(state.doc.nodes[node].name_text, struct_name);
    if (!status) {
        return std::unexpected(status.error());
    }
    const bool lwc = state.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    const std::array<std::string_view, 4> xyzw = {"X", "Y", "Z", "W"};
    const std::array<std::string_view, 3> pitch_yaw_roll = {"Pitch", "Yaw", "Roll"};
    switch (kind) {
    case NativeKind::vector:
        status =
            decode_component_sequence(state, reader, base_offset, node, xyzw, 3, true, lwc, depth);
        break;
    case NativeKind::vector3f:
        status =
            decode_component_sequence(state, reader, base_offset, node, xyzw, 3, false, lwc, depth);
        break;
    case NativeKind::vector2d:
        status =
            decode_component_sequence(state, reader, base_offset, node, xyzw, 2, true, lwc, depth);
        break;
    case NativeKind::vector2f:
        status =
            decode_component_sequence(state, reader, base_offset, node, xyzw, 2, false, lwc, depth);
        break;
    case NativeKind::vector4:
        status =
            decode_component_sequence(state, reader, base_offset, node, xyzw, 4, true, lwc, depth);
        break;
    case NativeKind::vector4f:
        status =
            decode_component_sequence(state, reader, base_offset, node, xyzw, 4, false, lwc, depth);
        break;
    case NativeKind::quat:
        status =
            decode_component_sequence(state, reader, base_offset, node, xyzw, 4, true, lwc, depth);
        break;
    case NativeKind::quat4f:
        status =
            decode_component_sequence(state, reader, base_offset, node, xyzw, 4, false, lwc, depth);
        break;
    case NativeKind::rotator:
    case NativeKind::rotator3f: {
        const bool double_variant = kind == NativeKind::rotator;
        for (const std::string_view name : pitch_yaw_roll) {
            status = decode_native_float_field(state, reader, base_offset, node, name,
                                               double_variant, lwc, depth);
            if (!status) {
                break;
            }
        }
        break;
    }
    case NativeKind::plane:
    case NativeKind::plane4f: {
        const bool double_variant = kind == NativeKind::plane;
        status = decode_component_sequence(state, reader, base_offset, node, xyzw, 4,
                                           double_variant, lwc, depth);
        break;
    }
    case NativeKind::matrix:
    case NativeKind::matrix44f: {
        const bool double_variant = kind == NativeKind::matrix;
        for (std::size_t row = 0; row < 4U; ++row) {
            for (std::size_t column = 0; column < 4U; ++column) {
                std::string name = "M[";
                name += std::to_string(row);
                name += "][";
                name += std::to_string(column);
                name += "]";
                status = decode_native_float_field(state, reader, base_offset, node, name,
                                                   double_variant, lwc, depth);
                if (!status) {
                    return std::unexpected(status.error());
                }
            }
        }
        break;
    }
    case NativeKind::color:
        status = decode_native_scalar_field(state, reader, base_offset, node, "DWColor",
                                            "UInt32Property", depth);
        break;
    case NativeKind::linear_color: {
        const std::array<std::string_view, 4> rgba = {"R", "G", "B", "A"};
        status =
            decode_component_sequence(state, reader, base_offset, node, rgba, 4, false, lwc, depth);
        break;
    }
    case NativeKind::box:
    case NativeKind::box3f: {
        const bool double_variant = kind == NativeKind::box;
        status = decode_nested_vector(state, reader, base_offset, node, "Min", 3, double_variant,
                                      lwc, depth);
        if (status) {
            status = decode_nested_vector(state, reader, base_offset, node, "Max", 3,
                                          double_variant, lwc, depth);
        }
        if (status) {
            status = decode_native_scalar_field(state, reader, base_offset, node, "IsValid",
                                                "ByteProperty", depth);
        }
        break;
    }
    case NativeKind::int_point: {
        const std::array<std::string_view, 2> names = {"X", "Y"};
        for (const std::string_view name : names) {
            status = decode_native_scalar_field(state, reader, base_offset, node, name,
                                                "IntProperty", depth);
            if (!status) {
                break;
            }
        }
        break;
    }
    case NativeKind::int_vector:
    case NativeKind::int_vector4: {
        const std::size_t count = kind == NativeKind::int_vector ? 3U : 4U;
        for (std::size_t index = 0; index < count; ++index) {
            status = decode_native_scalar_field(state, reader, base_offset, node, xyzw[index],
                                                "IntProperty", depth);
            if (!status) {
                break;
            }
        }
        break;
    }
    case NativeKind::guid: {
        const std::array<std::string_view, 4> words = {"A", "B", "C", "D"};
        for (const std::string_view word : words) {
            status = decode_native_scalar_field(state, reader, base_offset, node, word,
                                                "UInt32Property", depth);
            if (!status) {
                break;
            }
        }
        break;
    }
    case NativeKind::datetime:
    case NativeKind::timespan:
        status = decode_native_scalar_field(state, reader, base_offset, node, "Ticks",
                                            "Int64Property", depth);
        break;
    case NativeKind::frame_number:
        status = decode_native_scalar_field(state, reader, base_offset, node, "Value",
                                            "IntProperty", depth);
        break;
    case NativeKind::two_vectors:
        status = decode_nested_vector(state, reader, base_offset, node, "V1", 3, true, lwc, depth);
        if (status) {
            status =
                decode_nested_vector(state, reader, base_offset, node, "V2", 3, true, lwc, depth);
        }
        break;
    case NativeKind::sphere:
    case NativeKind::sphere3f: {
        const bool double_variant = kind == NativeKind::sphere;
        status = decode_nested_vector(state, reader, base_offset, node, "Center", 3, double_variant,
                                      lwc, depth);
        if (status) {
            status = decode_native_float_field(state, reader, base_offset, node, "W",
                                               double_variant, lwc, depth);
        }
        break;
    }
    case NativeKind::ray:
    case NativeKind::ray3f: {
        const bool double_variant = kind == NativeKind::ray;
        status = decode_nested_vector(state, reader, base_offset, node, "Origin", 3, double_variant,
                                      lwc, depth);
        if (status) {
            status = decode_nested_vector(state, reader, base_offset, node, "Direction", 3,
                                          double_variant, lwc, depth);
        }
        if (status) {
            status = decode_native_float_field(state, reader, base_offset, node, "MaxDistance",
                                               double_variant, lwc, depth);
        }
        break;
    }
    case NativeKind::none:
        return std::unexpected(struct_error(ErrorCategory::schema_unresolved,
                                            "Struct is not a known native layout", start,
                                            "struct.identity", "known-native-layout"));
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    state.finish_value(node, start, base_offset + reader.position() - start);
    return node;
}

/** Extracts the stored struct identity from a type descriptor. */
struct StructIdentity {
    std::string name;
    bool core_stock = false;
    bool has_type_tree_guid = false;
    std::string type_tree_guid;
};

ValueResult<StructIdentity> extract_struct_identity(const PropertyTypeSpec& type) {
    StructIdentity identity;
    if (type.children.empty()) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "StructProperty has no struct type child",
                                          GStructSection));
    }
    if (type.children.size() > 2U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "StructProperty type tree has too many children",
                                          GStructSection));
    }
    const PropertyTypeSpec& struct_node = type.children[0];
    identity.name = struct_node.name;
    if (identity.name.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "StructProperty struct identity is empty",
                                          GStructSection));
    }
    if (identity.name.size() > GMaxStructNameBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "StructProperty identity exceeds its bound",
                                          GStructSection));
    }
    if (type.legacy) {
        identity.core_stock = true;
        return identity;
    }
    if (type.children.size() == 2U) {
        if (type.children[1].name.empty()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "StructProperty GUID child name is empty",
                                              GStructSection));
        }
        identity.has_type_tree_guid = true;
        identity.type_tree_guid = type.children[1].name;
    }
    if (struct_node.children.size() == 1U) {
        const PropertyTypeSpec& owner = struct_node.children[0];
        identity.core_stock = owner.name == GCoreOwner && owner.children.empty();
    }
    return identity;
}

/** Records struct tag GUID metadata on the decoded struct node. */
Status apply_struct_identity(DecodeState& state, std::uint32_t node_index,
                             const PropertyTypeSpec& type, const StructIdentity& identity) {
    DecodedValueNode& node = state.doc.nodes[node_index];
    node.has_type_tree_struct_guid = identity.has_type_tree_guid;
    if (identity.has_type_tree_guid) {
        const Status guid_text =
            state.set_text(node.type_tree_struct_guid_text, identity.type_tree_guid);
        if (!guid_text) {
            return guid_text;
        }
    }
    if (!type.has_legacy_struct_guid) {
        return {};
    }
    node.has_legacy_struct_guid = true;
    const Guid& guid = type.legacy_struct_guid;
    const std::uint32_t words[GGuidWordCount] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0; word < GGuidWordCount; ++word) {
        for (std::size_t byte = 0; byte < GGuidWordBytes; ++byte) {
            node.legacy_struct_guid[word * GGuidWordBytes + byte] =
                static_cast<std::uint8_t>(words[word] >> (8U * byte));
        }
    }
    return {};
}

/** Parses a nested tagged struct stream and decodes its fields. */
ValueResult<std::uint32_t>
decode_tagged_struct_stream(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                            const StructIdentity& identity, bool known, bool require_exact_unknown,
                            std::uint32_t parent, std::uint32_t role, std::size_t depth) {
    const std::uint64_t stream_position = reader.position();
    if (state.strict_struct_proof &&
        !state.strict_struct_proof->covers(base_offset, stream_position, reader.remaining())) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property,
                       "Nested tagged struct coordinates exceed the proof extent", GStructSection,
                       base_offset));
    }
    const std::span<const std::uint8_t> remaining(reader.data() + stream_position,
                                                  static_cast<std::size_t>(reader.remaining()));
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(remaining, false, state.versions, state.package.names,
                                     state.limits, diagnostics, state.byte_swapped, false);
    if (!parsed) {
        if (known) {
            return std::unexpected(normalize_value_error(parsed.error()));
        }
        return std::unexpected(struct_error(
            ErrorCategory::schema_unresolved, "Unrecognized struct value is not a tagged stream",
            base_offset + stream_position, "struct.tagged-stream", "unknown-struct-not-tagged"));
    }
    state.diagnostics.merge(diagnostics);
    if (parsed->consumed_size > reader.remaining()) {
        return std::unexpected(struct_error(
            ErrorCategory::malformed_property, "Nested tagged struct exceeds its value region",
            base_offset + stream_position, "struct.tagged-stream", "value-region"));
    }
    if (!known && require_exact_unknown && parsed->consumed_size != remaining.size()) {
        return std::unexpected(
            struct_error(ErrorCategory::schema_unresolved,
                         "Unrecognized struct value has trailing bytes after its tagged stream",
                         base_offset + stream_position, "struct.tagged-stream", "exact-size"));
    }
    if (state.strict_struct_proof && parsed->consumed_size != remaining.size()) {
        return std::unexpected(struct_error(ErrorCategory::malformed_property,
                                            "Nested tagged struct does not consume its exact value",
                                            base_offset + stream_position, "struct.tagged-stream",
                                            "exact-size"));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, GValueKindStruct, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const std::uint32_t struct_node = *created;
    Status set_name = state.set_text(state.doc.nodes[struct_node].name_text, identity.name);
    if (!set_name) {
        return std::unexpected(set_name.error());
    }
    if (!known) {
        state.diagnostics.warning(
            ErrorCategory::schema_unresolved,
            "Struct type " + identity.name +
                " is not a known core layout; decoded as tagged property stream",
            GStructSection, true, base_offset + stream_position, "struct.identity",
            "known-core=false");
    }
    std::optional<property_detail::StrictTaggedStructOccurrences> occurrences;
    if (state.strict_struct_proof) {
        occurrences.emplace();
    }
    for (const TaggedPropertyTag& tag : parsed->properties) {
        if (state.strict_struct_proof) {
            const Status recorded = state.strict_struct_proof->observe(
                state.package, remaining, tag, base_offset + stream_position, depth, *occurrences);
            if (!recorded) {
                return std::unexpected(recorded.error());
            }
        }
        if (tag.terminator) {
            continue;
        }
        const ValueResult<PropertyTypeSpec> field_type =
            build_property_type_spec(state.package, tag);
        if (!field_type) {
            return std::unexpected(field_type.error());
        }
        const std::uint64_t field_offset = base_offset + stream_position + tag.value_offset;
        const ValueResult<std::uint32_t> field =
            decode_tagged_field(state, tag, *field_type, field_offset, tag.value_size, struct_node,
                                GValueRoleField, false, depth + 1U);
        if (!field) {
            return std::unexpected(field.error());
        }
        if (state.strict_struct_proof) {
            const Status proved =
                state.strict_struct_proof->verify_decoded(tag, state.doc.nodes[*field].kind);
            if (!proved) {
                return std::unexpected(proved.error());
            }
        }
    }
    const Status skipped = reader.skip(parsed->consumed_size);
    if (!skipped) {
        return std::unexpected(normalize_value_error(skipped.error()));
    }
    return struct_node;
}

} // namespace

/** Records a StructProperty type descriptor's identity metadata on a node. */
Status apply_struct_type_identity(DecodeState& state, std::uint32_t node_index,
                                  const PropertyTypeSpec& type) {
    const ValueResult<StructIdentity> identity = extract_struct_identity(type);
    if (!identity) {
        return std::unexpected(identity.error());
    }
    return apply_struct_identity(state, node_index, type, *identity);
}

ValueResult<std::uint32_t> decode_struct_value(DecodeState& state, BinaryReader& reader,
                                               std::uint64_t base_offset,
                                               const PropertyTypeSpec& type, std::uint32_t parent,
                                               std::uint32_t role, std::size_t depth, bool bare,
                                               const TaggedPropertyTag* source_tag) {
    const ValueResult<StructIdentity> identity = extract_struct_identity(type);
    if (!identity) {
        return std::unexpected(identity.error());
    }
    auto finish = [&](std::uint32_t node) -> ValueResult<std::uint32_t> {
        const Status applied = apply_struct_identity(state, node, type, *identity);
        if (!applied) {
            return std::unexpected(applied.error());
        }
        return node;
    };
    if (state.strict_struct_proof) {
        if (!source_tag || bare || identity->core_stock) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Cannot prove bare or built-in struct serialization",
                                              GStructSection));
        }
        const Status gated =
            state.strict_struct_proof->validate_struct_tag(state.package, *source_tag);
        if (!gated) {
            return std::unexpected(gated.error());
        }
        const ValueResult<std::uint32_t> decoded = decode_tagged_struct_stream(
            state, reader, base_offset, *identity, true, !bare, parent, role, depth);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        return finish(*decoded);
    }
    const NativeKind kind = native_kind(identity->name);
    const NativeStructSelectionInfo native_selection = native_struct_selection(identity->name);
    const bool modern = state.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName);
    const bool native_core_enabled =
        state.versions.ue4_at_least(ue4_version::kNativeImmutableStructs);
    constexpr std::int32_t GEditorAddedFontFaceAssets = 9;
    const bool font_data_gate = native_selection.kind != NativeStructKind::font_data ||
                                state.versions.editor_at_least(GEditorAddedFontFaceAssets);
    const bool material_input_kind =
        native_selection.kind == NativeStructKind::expression_input ||
        native_selection.kind == NativeStructKind::color_material_input ||
        native_selection.kind == NativeStructKind::scalar_material_input ||
        native_selection.kind == NativeStructKind::shading_model_material_input ||
        native_selection.kind == NativeStructKind::substrate_material_input ||
        native_selection.kind == NativeStructKind::vector_material_input ||
        native_selection.kind == NativeStructKind::vector2_material_input ||
        native_selection.kind == NativeStructKind::material_attributes_input;
    const bool material_input_gate =
        !material_input_kind ||
        state.versions.core_at_least(custom_version::kCoreMaterialInputNativeSerialize);
    const bool native_struct_gate = font_data_gate && material_input_gate;
    const bool binary_flag = source_tag != nullptr && source_tag->has_binary_or_native_serialize;
    const bool bare_element = source_tag == nullptr;
    const bool soft_path_identity =
        identity->name == "SoftObjectPath" || identity->name == "FSoftObjectPath" ||
        identity->name == GSoftClassStructName || identity->name == "FSoftClassPath";
    if (soft_path_identity && (binary_flag || !modern || bare_element)) {
        // The structured/archive serializer value region is the shared soft
        // object path encoding (indexed or inline, version-gated).
        const PropertyTypeSpec soft_type = leaf_type("SoftObjectProperty");
        const ValueResult<std::uint32_t> decoded = decode_typed_value(
            state, reader, base_offset, soft_type, parent, role, depth + 1U, true, nullptr);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        const Status named = state.set_text(state.doc.nodes[*decoded].name_text, identity->name);
        if (!named) {
            return std::unexpected(named.error());
        }
        return finish(*decoded);
    }
    if (identity->core_stock &&
        (identity->name == GTextStructName || identity->name == GFTextStructName) &&
        (binary_flag || !modern || bare_element)) {
        const ValueResult<std::uint32_t> decoded =
            decode_text_value(state, reader, base_offset, type, parent, role, depth);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        state.doc.nodes[*decoded].flags |= GValueFlagBinaryOrNative;
        return finish(*decoded);
    }
    if (native_selection.kind != NativeStructKind::none && native_struct_gate) {
        if (!modern || binary_flag || bare_element) {
            const ValueResult<std::uint32_t> decoded = decode_native_struct_serializer_value(
                state, reader, base_offset, identity->name, parent, role, depth);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            return finish(*decoded);
        }
    }
    if (material_input_kind && !material_input_gate && binary_flag && !bare_element) {
        // Below CoreObjectVersion MaterialInputNativeSerialize the bytes are
        // tagged/fall-through; an explicit binary/native flag cannot be proven.
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Native material input bytes require the Core material input version gate",
                       GStructSection));
    }
    // Core immutable structs use native serializers only from UE4 466
    // (Specifications/04-Versioning.md section 3.2). Older packages fall
    // through to their non-native serialization path instead of guessing
    // native bytes.
    if (identity->core_stock && kind != NativeKind::none && native_core_enabled) {
        if (!modern || binary_flag || bare_element) {
            const ValueResult<std::uint32_t> decoded = decode_native_structure(
                state, reader, base_offset, kind, identity->name, parent, role, depth);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            return finish(*decoded);
        }
    }
    if (binary_flag) {
        return std::unexpected(struct_error(
            ErrorCategory::schema_unresolved, "Unknown binary/native struct requires its schema",
            base_offset + reader.position(), "struct.identity", "binary/native-schema-required"));
    }
    const bool known_tagged_selection =
        native_selection.selection == NativeStructSelection::tagged_only ||
        native_selection.selection == NativeStructSelection::archive_fallthrough;
    const bool known = (identity->core_stock &&
                        (kind != NativeKind::none || known_tagged_struct(identity->name))) ||
                       known_tagged_selection ||
                       (native_selection.kind != NativeStructKind::none && !native_struct_gate);
    const bool require_exact_unknown = !bare && source_tag != nullptr;
    const ValueResult<std::uint32_t> decoded = decode_tagged_struct_stream(
        state, reader, base_offset, *identity, known, require_exact_unknown, parent, role, depth);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    return finish(*decoded);
}

} // namespace libuasset::value_detail
