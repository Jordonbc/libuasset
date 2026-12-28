// SPDX-License-Identifier: MPL-2.0

#include "world/world_scene_semantics_internal.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/object_property_frame.h"
#include "property/property_values.h"
#include "property/property_values_detail.h"
#include "property/typed_property_access.h"
#include "world/level_property_access.h"
#include "world/world_semantic_constants.h"

namespace libuasset::scene_semantics_detail {
namespace {

constexpr std::string_view GArrayProperty = "ArrayProperty";
constexpr std::string_view GObjectProperty = "ObjectProperty";
constexpr std::string_view GStructProperty = "StructProperty";

bool allowed_tag_flags(const TaggedPropertyTag& tag) {
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize ||
        tag.has_overridable_information || tag.experimental_overridable_logic ||
        tag.has_external_objects || tag.experimental_external_objects) {
        return false;
    }
    return true;
}

/** Rejects strict tag flags and array indexing, returning the resolved name. */
ValueResult<std::string> strict_tag_name(const Package& package, const TaggedPropertyTag& tag) {
    if (tag.has_array_index || tag.array_index != 0) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "Array-indexed tagged field is unsupported"));
    }
    if (!allowed_tag_flags(tag)) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Unsupported field tag flags or extensions"));
    }
    const ValueResult<std::string> name = resolve_name_ref(package, tag.name);
    if (!name) {
        return std::unexpected(name.error());
    }
    return name;
}

/** Validates a standard complete ArrayProperty<ObjectProperty> type tree. */
Status validate_object_array_type(const Package& package, const TaggedPropertyTag& tag) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    if (type->name != GArrayProperty || type->children.size() != 1U ||
        type->children[0U].name != GObjectProperty || !type->children[0U].children.empty()) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Expected standard ArrayProperty<ObjectProperty> type tree"));
    }
    // Modern complete type trees are nested under the single root node; the
    // legacy decoder exposes a flat root-and-child vector. Do not require
    // tag.type_tree.size() == 2 here.
    return {};
}

/** Validates an exact ObjectProperty type tree. */
Status validate_object_type(const Package& package, const TaggedPropertyTag& tag) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    if (type->name != GObjectProperty || !type->children.empty()) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Expected standard ObjectProperty type tree"));
    }
    return {};
}

/** Reads one numeric child value as double, requiring a numeric leaf kind. */
ValueResult<double> numeric_child_double(const DecodedValueNode& child) {
    if (child.kind < GValueKindInt8 || child.kind > GValueKindDouble ||
        child.role != GValueRoleField ||
        (child.flags &
         (GValueFlagUnknownFlags | GValueFlagOverrideRecord | GValueFlagBinaryOrNative)) != 0U ||
        child.first_child != GValueNoIndex) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "Struct axis is not a numeric scalar field"));
    }
    DecodedPropertyValue single;
    single.nodes.push_back(child);
    double number = 0.0;
    const Status status = value_number(single, number);
    if (!status) {
        return std::unexpected(status.error());
    }
    return number;
}

} // namespace

Error fail(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), GSection);
}

ValueResult<const DecodedValueNode*> value_root_node(const DecodedPropertyValue& value) {
    if (value.nodes.empty()) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "Decoded value has no root node"));
    }
    return &value.nodes.front();
}

ValueResult<DecodedPropertyValue> decode_exact_value(const Package& package,
                                                     const TaggedPropertyTag& tag,
                                                     std::span<const std::uint8_t> value_bytes) {
    ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, value_bytes, package.limits);
    if (!decoded) {
        return decoded;
    }
    const DecodedValueNode& root = decoded->nodes.front();
    if (root.value_offset != 0U || root.value_size != value_bytes.size()) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Property value did not consume its exact serialized bytes"));
    }
    if ((root.flags & (GValueFlagSkipped | GValueFlagUnknownFlags | GValueFlagOverrideRecord)) !=
        0U) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Property value has unsupported decoding flags"));
    }
    return decoded;
}

Status validate_leaf_type(const Package& package, const TaggedPropertyTag& tag,
                          std::string_view expected) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    if (type->name != expected || !type->children.empty()) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "Field has an unexpected property type tree"));
    }
    return {};
}

Status validate_stock_struct_type(const Package& package, const TaggedPropertyTag& tag,
                                  std::span<const std::string_view> allowed_names,
                                  std::string& out_name) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    if (type->name != GStructProperty || type->children.empty() || type->children.size() > 2U) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "StructProperty type tree is not standard"));
    }
    const PropertyTypeSpec& struct_node = type->children[0U];
    if (struct_node.name.empty() || std::find(allowed_names.begin(), allowed_names.end(),
                                              struct_node.name) == allowed_names.end()) {
        return std::unexpected(fail(ErrorCategory::unsupported_operation,
                                    "StructProperty has an unsupported struct identity"));
    }
    if (tag.modern) {
        if (struct_node.children.size() != 1U ||
            struct_node.children[0U].name != GWorldCoreUObjectPackagePath ||
            !struct_node.children[0U].children.empty()) {
            return std::unexpected(fail(ErrorCategory::schema_unresolved,
                                        "Modern StructProperty lacks CoreUObject stock owner"));
        }
    } else if (!tag.has_legacy_struct_name) {
        return std::unexpected(
            fail(ErrorCategory::malformed_property, "Legacy StructProperty lacks its struct name"));
    }
    out_name = struct_node.name;
    return {};
}

Status decode_struct_axes(const DecodedPropertyValue& value, const std::string& expected_struct,
                          std::span<const std::string_view> expected_axes, double out[4]) {
    const ValueResult<const DecodedValueNode*> root_result = value_root_node(value);
    if (!root_result) {
        return std::unexpected(root_result.error());
    }
    const DecodedValueNode& root = **root_result;
    if (root.kind != GValueKindStruct || root.child_count != expected_axes.size()) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Struct value has an unexpected child axis count"));
    }
    if (!node_text(value, root.name_text).empty() &&
        !package_ascii_name_equal(node_text(value, root.name_text), expected_struct)) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Struct value name does not match its type identity"));
    }
    bool seen[4] = {false, false, false, false};
    return for_each_child(value, root, [&](std::uint32_t, const DecodedValueNode& child) -> Status {
        const std::string label = node_text(value, child.property_name_text);
        std::size_t axis = expected_axes.size();
        for (std::size_t index = 0U; index < expected_axes.size(); ++index) {
            if (label == expected_axes[index]) {
                axis = index;
                break;
            }
        }
        if (axis == expected_axes.size() || seen[axis]) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Struct value has an unexpected or duplicate axis"));
        }
        const ValueResult<double> number = numeric_child_double(child);
        if (!number) {
            return std::unexpected(number.error());
        }
        seen[axis] = true;
        out[axis] = *number;
        return {};
    });
}

Status find_strict_tag(const ExportPropertyFrame& frame, const Package& package,
                       std::string_view wanted, bool& found, const TaggedPropertyTag*& tag,
                       std::span<const std::uint8_t>& value_bytes) {
    found = false;
    tag = nullptr;
    value_bytes = {};
    for (const TaggedPropertyTag& candidate : frame.properties) {
        if (candidate.terminator) {
            break;
        }
        const ValueResult<std::string> name = strict_tag_name(package, candidate);
        if (!name) {
            return std::unexpected(name.error());
        }
        if (*name != wanted) {
            continue;
        }
        if (found) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Duplicate top-level tagged field identity"));
        }
        found = true;
        tag = &candidate;
        if (candidate.skipped_serialize) {
            continue;
        }
        if (candidate.root_type_name == GBoolProperty) {
            // Tagged BoolProperty stores its value in the tag itself and legally
            // has no value bytes; keep the empty value slice for the generic decoder.
            value_bytes = {};
            continue;
        }
        if (!candidate.has_value_bytes) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Tagged field has no serialized value bytes"));
        }
        const std::uint64_t offset = frame.stream_offset + candidate.value_offset;
        if (offset > frame.payload.size() ||
            candidate.value_size > frame.payload.size() - static_cast<std::size_t>(offset)) {
            return std::unexpected(fail(ErrorCategory::malformed_property,
                                        "Tagged field value exceeds its export payload"));
        }
        value_bytes = frame.payload.subspan(static_cast<std::size_t>(offset),
                                            static_cast<std::size_t>(candidate.value_size));
    }
    return {};
}

Status decode_object_ref_array(const Package& package, const TaggedPropertyTag& tag,
                               std::span<const std::uint8_t> value_bytes,
                               std::vector<std::int32_t>& out) {
    const Status type = validate_object_array_type(package, tag);
    if (!type) {
        return type;
    }
    const ValueResult<DecodedPropertyValue> decoded = decode_exact_value(package, tag, value_bytes);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    const ValueResult<const DecodedValueNode*> root_result = value_root_node(*decoded);
    if (!root_result) {
        return std::unexpected(root_result.error());
    }
    const DecodedValueNode& root = **root_result;
    if (root.kind != GValueKindArray || root.element_count != root.child_count) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Object reference array node is not a standard Array"));
    }
    out.clear();
    return for_each_child(
        *decoded, root, [&](std::uint32_t, const DecodedValueNode& child) -> Status {
            if (child.role != GValueRoleElement || child.kind != GValueKindObjectRef ||
                !child.has_package_index) {
                return std::unexpected(fail(ErrorCategory::malformed_property,
                                            "Array element is not an ObjectProperty reference"));
            }
            if (!classify_reference(package, child.package_index).valid) {
                return std::unexpected(fail(ErrorCategory::malformed_property,
                                            "Object reference package index is out of range"));
            }
            out.push_back(child.package_index);
            return {};
        });
}

Status decode_object_ref_field(const Package& package, const TaggedPropertyTag& tag,
                               std::span<const std::uint8_t> value_bytes, std::int32_t& out_ref) {
    const Status type = validate_object_type(package, tag);
    if (!type) {
        return type;
    }
    const ValueResult<DecodedPropertyValue> decoded = decode_exact_value(package, tag, value_bytes);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    const ValueResult<const DecodedValueNode*> root_result = value_root_node(*decoded);
    if (!root_result) {
        return std::unexpected(root_result.error());
    }
    const DecodedValueNode& root = **root_result;
    if (root.kind != GValueKindObjectRef || !root.has_package_index) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "ObjectProperty field did not decode an object reference"));
    }
    if (!classify_reference(package, root.package_index).valid) {
        return std::unexpected(fail(ErrorCategory::malformed_property,
                                    "Object reference package index is out of range"));
    }
    out_ref = root.package_index;
    return {};
}

} // namespace libuasset::scene_semantics_detail
