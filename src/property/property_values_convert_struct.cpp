// SPDX-License-Identifier: MPL-2.0

#include "property/property_values_convert_internal.h"

#include <cmath>
#include <string_view>

namespace libuasset::value_detail {
namespace {

constexpr const char* GConvertSection = "property-convert";
constexpr std::string_view GNoneName = "None";

/** Struct variant family identifiers for core float/double compatibility. */
enum class StructFamily {
    none,
    vector,
    vector2,
    vector4,
    quat,
    rotator,
    matrix,
    box,
    plane,
    sphere,
    ray
};

enum class StructPrecision { none, single, wide };

struct StructVariant {
    StructFamily family = StructFamily::none;
    StructPrecision precision = StructPrecision::none;
};

/** Classifies a core struct name into a variant family and precision. */
StructVariant classify_struct_variant(std::string_view name) noexcept {
    struct Entry {
        std::string_view name;
        StructVariant variant;
    };
    static constexpr Entry GEntries[] = {
        {"Vector", {StructFamily::vector, StructPrecision::wide}},
        {"FVector", {StructFamily::vector, StructPrecision::wide}},
        {"Vector3d", {StructFamily::vector, StructPrecision::wide}},
        {"FVector3d", {StructFamily::vector, StructPrecision::wide}},
        {"Vector3f", {StructFamily::vector, StructPrecision::single}},
        {"FVector3f", {StructFamily::vector, StructPrecision::single}},
        {"Vector2D", {StructFamily::vector2, StructPrecision::wide}},
        {"FVector2D", {StructFamily::vector2, StructPrecision::wide}},
        {"Vector2d", {StructFamily::vector2, StructPrecision::wide}},
        {"FVector2d", {StructFamily::vector2, StructPrecision::wide}},
        {"Vector2f", {StructFamily::vector2, StructPrecision::single}},
        {"FVector2f", {StructFamily::vector2, StructPrecision::single}},
        {"Vector4", {StructFamily::vector4, StructPrecision::wide}},
        {"FVector4", {StructFamily::vector4, StructPrecision::wide}},
        {"Vector4d", {StructFamily::vector4, StructPrecision::wide}},
        {"FVector4d", {StructFamily::vector4, StructPrecision::wide}},
        {"Vector4f", {StructFamily::vector4, StructPrecision::single}},
        {"FVector4f", {StructFamily::vector4, StructPrecision::single}},
        {"Quat", {StructFamily::quat, StructPrecision::wide}},
        {"FQuat", {StructFamily::quat, StructPrecision::wide}},
        {"Quat4d", {StructFamily::quat, StructPrecision::wide}},
        {"FQuat4d", {StructFamily::quat, StructPrecision::wide}},
        {"Quat4f", {StructFamily::quat, StructPrecision::single}},
        {"FQuat4f", {StructFamily::quat, StructPrecision::single}},
        {"Rotator", {StructFamily::rotator, StructPrecision::wide}},
        {"FRotator", {StructFamily::rotator, StructPrecision::wide}},
        {"Rotator3d", {StructFamily::rotator, StructPrecision::wide}},
        {"FRotator3d", {StructFamily::rotator, StructPrecision::wide}},
        {"Rotator3f", {StructFamily::rotator, StructPrecision::single}},
        {"FRotator3f", {StructFamily::rotator, StructPrecision::single}},
        {"Matrix", {StructFamily::matrix, StructPrecision::wide}},
        {"FMatrix", {StructFamily::matrix, StructPrecision::wide}},
        {"Matrix44d", {StructFamily::matrix, StructPrecision::wide}},
        {"FMatrix44d", {StructFamily::matrix, StructPrecision::wide}},
        {"Matrix44f", {StructFamily::matrix, StructPrecision::single}},
        {"FMatrix44f", {StructFamily::matrix, StructPrecision::single}},
        {"Box", {StructFamily::box, StructPrecision::wide}},
        {"FBox", {StructFamily::box, StructPrecision::wide}},
        {"Box3d", {StructFamily::box, StructPrecision::wide}},
        {"FBox3d", {StructFamily::box, StructPrecision::wide}},
        {"Box3f", {StructFamily::box, StructPrecision::single}},
        {"FBox3f", {StructFamily::box, StructPrecision::single}},
        {"Plane", {StructFamily::plane, StructPrecision::wide}},
        {"FPlane", {StructFamily::plane, StructPrecision::wide}},
        {"Plane4d", {StructFamily::plane, StructPrecision::wide}},
        {"FPlane4d", {StructFamily::plane, StructPrecision::wide}},
        {"Plane4f", {StructFamily::plane, StructPrecision::single}},
        {"FPlane4f", {StructFamily::plane, StructPrecision::single}},
        {"Sphere", {StructFamily::sphere, StructPrecision::wide}},
        {"FSphere", {StructFamily::sphere, StructPrecision::wide}},
        {"Sphere3d", {StructFamily::sphere, StructPrecision::wide}},
        {"FSphere3d", {StructFamily::sphere, StructPrecision::wide}},
        {"Sphere3f", {StructFamily::sphere, StructPrecision::single}},
        {"FSphere3f", {StructFamily::sphere, StructPrecision::single}},
        {"Ray", {StructFamily::ray, StructPrecision::wide}},
        {"FRay", {StructFamily::ray, StructPrecision::wide}},
        {"Ray3d", {StructFamily::ray, StructPrecision::wide}},
        {"FRay3d", {StructFamily::ray, StructPrecision::wide}},
        {"Ray3f", {StructFamily::ray, StructPrecision::single}},
        {"FRay3f", {StructFamily::ray, StructPrecision::single}}};
    for (const Entry& entry : GEntries) {
        if (entry.name == name) {
            return entry.variant;
        }
    }
    return {};
}

/** Widens all float components under a native core struct node to doubles. */
Status widen_struct_components(ConvertContext const& context, std::uint32_t node_index,
                               bool& any_changed) {
    DecodedValueNode& node = context.document.nodes[node_index];
    if (node.kind == GValueKindFloat) {
        const float value = node.numeric.value.f32;
        if (std::isnan(value)) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "NaN component cannot be widened by LWC variant conversion",
                           GConvertSection, node.value_offset));
        }
        node.numeric.kind = NumericKind::float64;
        node.numeric.value.f64 = static_cast<double>(value);
        node.kind = GValueKindDouble;
        node.flags |= GValueFlagConverted;
        any_changed = true;
    } else if (node.kind == GValueKindStruct) {
        std::uint32_t child = node.first_child;
        while (child != GValueNoIndex) {
            const std::uint32_t next = context.document.nodes[child].next_sibling;
            const Status status = widen_struct_components(context, child, any_changed);
            if (!status) {
                return status;
            }
            child = next;
        }
    }
    return {};
}

} // namespace

bool struct_type_name(const PropertyTypeSpec& type, std::string& out) {
    if (type.name != "StructProperty" || type.children.empty() || type.children.size() > 2U) {
        return false;
    }
    out = type.children[0].name;
    return !out.empty() && out != GNoneName;
}

Status convert_struct(ConvertContext const& context, std::uint32_t node_index,
                      const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                      bool& changed) {
    std::string stored_name;
    std::string destination_name;
    if (!struct_type_name(stored, stored_name) ||
        !struct_type_name(destination, destination_name)) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Struct type descriptor lacks a resolvable identity",
                                          GConvertSection));
    }
    if (stored_name == destination_name) {
        return {};
    }
    const StructVariant source = classify_struct_variant(stored_name);
    const StructVariant target = classify_struct_variant(destination_name);
    if (source.family == StructFamily::none || source.family != target.family) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Struct type mismatch requires a resolved schema",
                                          GConvertSection));
    }
    if (source.precision == target.precision) {
        return {};
    }
    if (source.precision == StructPrecision::single && target.precision == StructPrecision::wide) {
        DecodedValueNode& node = context.document.nodes[node_index];
        if (node.kind != GValueKindStruct) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Core struct variant node is not a decoded struct",
                                              GConvertSection, node.value_offset));
        }
        bool any = false;
        const Status widened = widen_struct_components(context, node_index, any);
        if (!widened) {
            return widened;
        }
        if (!context.set_text(node.name_text, destination_name)) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Failed to record struct identity text",
                                              GConvertSection));
        }
        node.flags |= GValueFlagConverted;
        (void)any;
        changed = true;
        return {};
    }
    return std::unexpected(
        make_error(ErrorCategory::unsupported_operation,
                   "Narrowing a wide core struct variant requires an explicit conversion schema",
                   GConvertSection));
}

} // namespace libuasset::value_detail
