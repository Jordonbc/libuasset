// SPDX-License-Identifier: MPL-2.0

#include "world/world_scene_semantics.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "package/package.h"
#include "property/property_values.h"
#include "property/property_values_detail.h"
#include "world/world_scene_semantics_internal.h"

namespace libuasset {
namespace {

using scene_semantics_detail::decode_exact_value;
using scene_semantics_detail::decode_object_ref_array;
using scene_semantics_detail::decode_object_ref_field;
using scene_semantics_detail::decode_struct_axes;
using scene_semantics_detail::fail;
using scene_semantics_detail::find_strict_tag;
using scene_semantics_detail::GBoolProperty;
using scene_semantics_detail::GNameProperty;
using scene_semantics_detail::validate_leaf_type;
using scene_semantics_detail::validate_stock_struct_type;
using scene_semantics_detail::value_root_node;

constexpr std::string_view GAttachParentField = "AttachParent";
constexpr std::string_view GAttachSocketNameField = "AttachSocketName";
constexpr std::string_view GRelativeLocationField = "RelativeLocation";
constexpr std::string_view GRelativeRotationField = "RelativeRotation";
constexpr std::string_view GRelativeScale3DField = "RelativeScale3D";
constexpr std::string_view GAbsoluteLocationField = "bAbsoluteLocation";
constexpr std::string_view GAbsoluteRotationField = "bAbsoluteRotation";
constexpr std::string_view GAbsoluteScaleField = "bAbsoluteScale";
constexpr std::string_view GAttachChildrenField = "AttachChildren";
constexpr std::string_view GStructProperty = "StructProperty";
constexpr std::string_view GNoneName = "None";

} // namespace

ValueResult<SceneComponentFieldsDecode> decode_scene_component_fields(const Package& package,
                                                                      std::uint32_t export_index) {
    const ValueResult<ExportPropertyFrame> frame_result =
        read_authoritative_property_frame(package, export_index);
    if (!frame_result) {
        return std::unexpected(frame_result.error());
    }
    const ExportPropertyFrame& frame = *frame_result;
    SceneComponentFieldsDecode result;

    struct FieldSpec {
        std::string_view name;
        SceneFieldState SceneComponentFieldsDecode::* state;
    };
    static constexpr FieldSpec GFields[] = {
        {GAttachParentField, &SceneComponentFieldsDecode::attach_parent_state},
        {GAttachSocketNameField, &SceneComponentFieldsDecode::attach_socket_name_state},
        {GRelativeLocationField, &SceneComponentFieldsDecode::relative_location_state},
        {GRelativeRotationField, &SceneComponentFieldsDecode::relative_rotation_state},
        {GRelativeScale3DField, &SceneComponentFieldsDecode::relative_scale3d_state},
        {GAbsoluteLocationField, &SceneComponentFieldsDecode::absolute_location_state},
        {GAbsoluteRotationField, &SceneComponentFieldsDecode::absolute_rotation_state},
        {GAbsoluteScaleField, &SceneComponentFieldsDecode::absolute_scale_state},
        {GAttachChildrenField, &SceneComponentFieldsDecode::attach_children_state}};

    struct FieldRead {
        bool found = false;
        bool skipped = false;
        const TaggedPropertyTag* tag = nullptr;
        std::span<const std::uint8_t> value_bytes;
        SceneFieldState state = SceneFieldState::absent;
    };
    std::array<FieldRead, std::size(GFields)> reads{};
    for (std::size_t index = 0U; index < std::size(GFields); ++index) {
        FieldRead& read = reads[index];
        const Status located = find_strict_tag(frame, package, GFields[index].name, read.found,
                                               read.tag, read.value_bytes);
        if (!located) {
            return std::unexpected(located.error());
        }
        if (!read.found) {
            read.state = SceneFieldState::absent;
        } else if (read.tag->skipped_serialize) {
            read.state = SceneFieldState::skipped;
        } else {
            read.state = SceneFieldState::present;
        }
        result.*GFields[index].state = read.state;
    }
    constexpr std::size_t KAttachParent = 0U;
    constexpr std::size_t KAttachSocket = 1U;
    constexpr std::size_t KRelativeLocation = 2U;
    constexpr std::size_t KRelativeRotation = 3U;
    constexpr std::size_t KRelativeScale3D = 4U;
    constexpr std::size_t KAbsoluteLocation = 5U;
    constexpr std::size_t KAbsoluteRotation = 6U;
    constexpr std::size_t KAbsoluteScale = 7U;
    constexpr std::size_t KAttachChildren = 8U;

    if (reads[KAttachParent].state == SceneFieldState::present) {
        std::int32_t ref = 0;
        const Status decoded = decode_object_ref_field(package, *reads[KAttachParent].tag,
                                                       reads[KAttachParent].value_bytes, ref);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        result.attach_parent_ref = ref;
        result.has_attach_parent_ref = true;
    }
    if (reads[KAttachSocket].state == SceneFieldState::present) {
        const TaggedPropertyTag& tag = *reads[KAttachSocket].tag;
        const Status type = validate_leaf_type(package, tag, GNameProperty);
        if (!type) {
            return std::unexpected(type.error());
        }
        const ValueResult<DecodedPropertyValue> decoded =
            decode_exact_value(package, tag, reads[KAttachSocket].value_bytes);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        const ValueResult<const DecodedValueNode*> root_result = value_root_node(*decoded);
        if (!root_result) {
            return std::unexpected(root_result.error());
        }
        const DecodedValueNode& root = **root_result;
        if (root.kind != GValueKindName || !root.has_name_ref) {
            return std::unexpected(
                fail(ErrorCategory::malformed_property, "AttachSocketName is not a stored FName"));
        }
        const ValueResult<std::string> text = resolve_name_ref(package, root.name_ref);
        if (!text) {
            return std::unexpected(text.error());
        }
        result.attach_socket_name.index = root.name_ref.index;
        result.attach_socket_name.number = root.name_ref.number;
        result.is_socket_name_none =
            root.name_ref.number == 0 && package.names.is_none(root.name_ref) && *text == GNoneName;
    }
    static constexpr std::string_view GVectorNames[] = {"Vector",    "FVector",  "Vector3d",
                                                        "FVector3d", "Vector3f", "FVector3f"};
    static constexpr std::string_view GVectorAxes[] = {"X", "Y", "Z"};
    static constexpr std::string_view GRotatorNames[] = {"Rotator",    "FRotator",  "Rotator3d",
                                                         "FRotator3d", "Rotator3f", "FRotator3f"};
    static constexpr std::string_view GRotatorAxes[] = {"Pitch", "Yaw", "Roll"};
    static constexpr std::string_view GQuatNames[] = {"Quat",    "FQuat",  "Quat4d",
                                                      "FQuat4d", "Quat4f", "FQuat4f"};
    static constexpr std::string_view GQuatAxes[] = {"X", "Y", "Z", "W"};

    auto decode_vector = [&](const FieldRead& read, double out[3], bool& decoded_flag) -> Status {
        std::string struct_name;
        const Status type =
            validate_stock_struct_type(package, *read.tag, GVectorNames, struct_name);
        if (!type) {
            return type;
        }
        const ValueResult<DecodedPropertyValue> value =
            decode_exact_value(package, *read.tag, read.value_bytes);
        if (!value) {
            return std::unexpected(value.error());
        }
        double axes[4] = {};
        const Status status = decode_struct_axes(*value, struct_name, GVectorAxes, axes);
        if (!status) {
            return status;
        }
        out[0] = axes[0];
        out[1] = axes[1];
        out[2] = axes[2];
        decoded_flag = true;
        return {};
    };
    if (reads[KRelativeLocation].state == SceneFieldState::present) {
        const Status status = decode_vector(reads[KRelativeLocation], result.relative_location,
                                            result.relative_location_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KRelativeScale3D].state == SceneFieldState::present) {
        const Status status = decode_vector(reads[KRelativeScale3D], result.relative_scale3d,
                                            result.relative_scale3d_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KRelativeRotation].state == SceneFieldState::present) {
        const TaggedPropertyTag& tag = *reads[KRelativeRotation].tag;
        const ValueResult<PropertyTypeSpec> type_spec =
            value_detail::build_property_type_spec(package, tag);
        if (!type_spec) {
            return std::unexpected(type_spec.error());
        }
        if (type_spec->name != GStructProperty || type_spec->children.empty()) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "RelativeRotation is not a StructProperty"));
        }
        const std::string& candidate = type_spec->children.front().name;
        const bool rotator = std::find(std::begin(GRotatorNames), std::end(GRotatorNames),
                                       candidate) != std::end(GRotatorNames);
        std::string struct_name;
        const Status type =
            validate_stock_struct_type(package, tag,
                                       rotator ? std::span<const std::string_view>(GRotatorNames)
                                               : std::span<const std::string_view>(GQuatNames),
                                       struct_name);
        if (!type) {
            return std::unexpected(type.error());
        }
        const ValueResult<DecodedPropertyValue> value =
            decode_exact_value(package, tag, reads[KRelativeRotation].value_bytes);
        if (!value) {
            return std::unexpected(value.error());
        }
        const std::span<const std::string_view> axes =
            rotator ? std::span<const std::string_view>(GRotatorAxes)
                    : std::span<const std::string_view>(GQuatAxes);
        const Status status =
            decode_struct_axes(*value, struct_name, axes, result.relative_rotation);
        if (!status) {
            return std::unexpected(status.error());
        }
        result.rotation_representation = rotator ? SceneRotationRepresentation::rotator
                                                 : SceneRotationRepresentation::quaternion;
        result.relative_rotation_decoded = true;
    }
    auto decode_bool = [&](const FieldRead& read, bool& out_value, bool& decoded_flag) -> Status {
        const Status type = validate_leaf_type(package, *read.tag, GBoolProperty);
        if (!type) {
            return type;
        }
        const ValueResult<DecodedPropertyValue> value =
            decode_exact_value(package, *read.tag, read.value_bytes);
        if (!value) {
            return std::unexpected(value.error());
        }
        const ValueResult<const DecodedValueNode*> root_result = value_root_node(*value);
        if (!root_result) {
            return std::unexpected(root_result.error());
        }
        if ((*root_result)->kind != GValueKindBool) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "BoolProperty field did not decode a boolean"));
        }
        out_value = (*root_result)->boolean != 0U;
        decoded_flag = true;
        return {};
    };
    if (reads[KAbsoluteLocation].state == SceneFieldState::present) {
        const Status status = decode_bool(reads[KAbsoluteLocation], result.absolute_location_value,
                                          result.absolute_location_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KAbsoluteRotation].state == SceneFieldState::present) {
        const Status status = decode_bool(reads[KAbsoluteRotation], result.absolute_rotation_value,
                                          result.absolute_rotation_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KAbsoluteScale].state == SceneFieldState::present) {
        const Status status = decode_bool(reads[KAbsoluteScale], result.absolute_scale_value,
                                          result.absolute_scale_decoded);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (reads[KAttachChildren].state == SceneFieldState::present) {
        const Status status =
            decode_object_ref_array(package, *reads[KAttachChildren].tag,
                                    reads[KAttachChildren].value_bytes, result.attach_children);
        if (!status) {
            return std::unexpected(status.error());
        }
        result.attach_children_decoded = true;
    }
    return result;
}

} // namespace libuasset
