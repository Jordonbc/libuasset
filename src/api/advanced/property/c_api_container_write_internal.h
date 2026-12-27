// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <span>
#include <utility>
#include <vector>

#include <libuasset/advanced/property/container_semantics.h>
#include <libuasset/advanced/property/container_write.h>

#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_numeric_internal.h"
#include "format/binary_types.h"
#include "property/container_value_encode.h"

namespace libuasset::c_api_detail {

/** Translates one public FString into private pre-encoded wire bytes. */
inline ValueResult<std::vector<std::uint8_t>>
translate_fstring_wire(const uasset_fstring_value* value, bool swapped) {
    if (value == nullptr) {
        return {};
    }
    const ValueResult<std::vector<std::uint8_t>> encoded =
        encode_public_fstring_wire(*value, swapped);
    if (!encoded) {
        return std::unexpected(container_detail::container_error(ErrorCategory::invalid_argument,
                                                                 "Invalid FString value"));
    }
    return *encoded;
}

/** Translates a public unary schema step kind into the private container kind. */
inline container_detail::ContainerValueKind translate_unary_kind(std::uint32_t kind) noexcept {
    return static_cast<container_detail::ContainerValueKind>(kind);
}

/** Translates public unary schema steps into the private container model. */
inline std::vector<container_detail::UnaryContainerSchemaStep>
translate_unary_schema(std::span<const uasset_container_write_schema_step> schema) {
    std::vector<container_detail::UnaryContainerSchemaStep> result;
    result.reserve(schema.size());
    for (const uasset_container_write_schema_step& step : schema) {
        result.push_back(
            {translate_unary_kind(step.kind), numeric_kind_from_id(step.numeric_kind)});
    }
    return result;
}

/** Translates flat public value nodes into the private container model. */
inline ValueResult<std::vector<container_detail::UnaryContainerValueNode>>
translate_unary_nodes(std::span<const uasset_container_write_node> nodes, bool swapped) {
    std::vector<container_detail::UnaryContainerValueNode> result;
    result.reserve(nodes.size());
    for (const uasset_container_write_node& node : nodes) {
        container_detail::UnaryContainerValueNode translated;
        translated.kind = translate_unary_kind(node.kind);
        translated.child_count = node.child_count;
        switch (translated.kind) {
        case container_detail::ContainerValueKind::numeric:
            translated.numeric = numeric_value_from_public(node.value.numeric);
            break;
        case container_detail::ContainerValueKind::boolean:
            translated.boolean = node.value.boolean;
            break;
        case container_detail::ContainerValueKind::name:
            translated.name = {node.value.name.index, node.value.name.number};
            break;
        case container_detail::ContainerValueKind::fstring: {
            const ValueResult<std::vector<std::uint8_t>> wire =
                translate_fstring_wire(node.value.fstring, swapped);
            if (!wire)
                return std::unexpected(wire.error());
            translated.fstring = std::move(*wire);
            break;
        }
        default:
            break;
        }
        result.push_back(std::move(translated));
    }
    return result;
}

/** Translates public FName references into the private name model. */
inline std::vector<NameRef> translate_name_refs(std::span<const uasset_name_ref> names) {
    std::vector<NameRef> result;
    result.reserve(names.size());
    for (const uasset_name_ref& name : names) {
        result.push_back({name.index, name.number});
    }
    return result;
}

/** Copies public legacy-tag metadata onto the private schema step. */
inline void translate_legacy_tag(const uasset_typed_container_legacy_tag& tag,
                                 container_detail::ContainerSchemaStep& translated) {
    translated.legacy_tag_present = true;
    translated.legacy_property_name = {tag.property_name.index, tag.property_name.number};
    translated.legacy_type_name = {tag.type_name.index, tag.type_name.number};
    translated.legacy_inner_type_name = {tag.inner_type_name.index, tag.inner_type_name.number};
    translated.legacy_value_type_name = {tag.value_type_name.index, tag.value_type_name.number};
    translated.legacy_struct_name = {tag.struct_name.index, tag.struct_name.number};
    translated.legacy_enum_name = {tag.enum_name.index, tag.enum_name.number};
    translated.legacy_has_property_guid = tag.has_property_guid != 0U;
    translated.legacy_property_guid = {tag.property_guid_words[0], tag.property_guid_words[1],
                                       tag.property_guid_words[2], tag.property_guid_words[3]};
    translated.legacy_has_struct_guid = tag.has_struct_guid != 0U;
    translated.legacy_struct_guid = {tag.struct_guid_words[0], tag.struct_guid_words[1],
                                     tag.struct_guid_words[2], tag.struct_guid_words[3]};
}

/** Translates one public struct codec descriptor into the private callback contract. */
inline container_detail::ContainerStructCodec
translate_struct_codec(const uasset_typed_container_struct_codec& codec) {
    container_detail::ContainerStructCodec translated;
    translated.user = const_cast<uasset_typed_container_struct_codec*>(&codec);
    translated.schema = codec.schema;
    if (codec.decode != nullptr) {
translated.decode = [](void* user, const container_detail::PackageCallbackHandle* package,
std::uint8_t swapped, const void* schema, const std::uint8_t* data,
std::size_t size, std::size_t* out_consumed) -> Status {
const auto* source = static_cast<const uasset_typed_container_struct_codec*>(user);
uasset_error error{};
const uasset_status status = source->decode(
source->user, reinterpret_cast<const uasset_package*>(package), swapped, schema,
data, size, out_consumed, &error);
if (status != UASSET_OK) {
return std::unexpected(hook_error_from_status(status, error, "container-semantics", 0U));
}
return {};
};
}
    if (codec.encode != nullptr) {
translated.encode = [](void* user, const container_detail::PackageCallbackHandle* package,
std::uint8_t swapped, const void* schema, const void* context,
const std::uint8_t** out_data, std::size_t* out_size) -> Status {
const auto* source = static_cast<const uasset_typed_container_struct_codec*>(user);
uasset_error error{};
const uasset_status status = source->encode(
source->user, reinterpret_cast<const uasset_package*>(package), swapped, schema,
context, out_data, out_size, &error);
if (status != UASSET_OK) {
return std::unexpected(hook_error_from_status(status, error, "container-semantics", 0U));
}
return {};
};
}
    return translated;
}

/** Translates one public typed-container schema step into the private step model. */
inline container_detail::ContainerSchemaStep
translate_container_schema_step(const uasset_typed_container_schema_step& step) {
    container_detail::ContainerSchemaStep translated;
    translated.kind = static_cast<container_detail::ContainerValueKind>(step.kind);
    translated.numeric_kind = numeric_kind_from_id(step.numeric_kind);
    translated.flags = step.flags;
    translated.type_name = step.type_name;
    return translated;
}

/** Translates public typed-container schema steps into private steps. */
inline std::vector<container_detail::ContainerSchemaStep>
translate_container_schema(std::span<const uasset_typed_container_schema_step> steps) {
    std::vector<container_detail::ContainerSchemaStep> translated;
    translated.reserve(steps.size());
    for (const uasset_typed_container_schema_step& step : steps) {
        container_detail::ContainerSchemaStep entry = translate_container_schema_step(step);
        if (step.struct_codec != nullptr) {
            entry.struct_codec = translate_struct_codec(*step.struct_codec);
        }
        if (step.legacy_tag != nullptr) {
            translate_legacy_tag(*step.legacy_tag, entry);
        }
        translated.push_back(entry);
    }
    return translated;
}

/** Translates public typed-container value nodes into private nodes. */
inline ValueResult<std::vector<container_detail::ContainerNodeValue>>
translate_container_nodes(std::span<const uasset_typed_container_node> nodes, bool swapped) {
    std::vector<container_detail::ContainerNodeValue> result;
    result.reserve(nodes.size());
    for (const uasset_typed_container_node& node : nodes) {
        container_detail::ContainerNodeValue translated;
        translated.kind = static_cast<container_detail::ContainerValueKind>(node.kind);
        translated.flags = node.flags;
        translated.member_flags = node.member_flags;
        translated.child_count = node.child_count;
        switch (translated.kind) {
        case container_detail::ContainerValueKind::numeric:
            translated.numeric = numeric_value_from_public(node.value.numeric);
            break;
        case container_detail::ContainerValueKind::boolean:
            translated.boolean = node.value.boolean;
            break;
        case container_detail::ContainerValueKind::byte:
            translated.byte = node.value.byte;
            translated.name = {node.value.name.index, node.value.name.number};
            break;
        case container_detail::ContainerValueKind::name:
        case container_detail::ContainerValueKind::enum_value:
            translated.name = {node.value.name.index, node.value.name.number};
            break;
        case container_detail::ContainerValueKind::fstring: {
            const ValueResult<std::vector<std::uint8_t>> wire =
                translate_fstring_wire(node.value.fstring, swapped);
            if (!wire)
                return std::unexpected(wire.error());
            translated.fstring = std::move(*wire);
            break;
        }
        case container_detail::ContainerValueKind::object:
            translated.package_index = node.value.package_index;
            break;
        case container_detail::ContainerValueKind::structure:
            translated.struct_context = node.value.structure.context;
            if (node.value.structure.size > 0U) {
                translated.struct_data = std::span<const std::uint8_t>(node.value.structure.data,
                                                                       node.value.structure.size);
            }
            break;
        case container_detail::ContainerValueKind::soft_path:
            translated.soft_path_table_index = node.value.soft_path.table_index;
            translated.soft_path_package_name = {node.value.soft_path.package_name.index,
                                                 node.value.soft_path.package_name.number};
            translated.soft_path_asset_name = {node.value.soft_path.asset_name.index,
                                               node.value.soft_path.asset_name.number};
            if (node.value.soft_path.sub_path_length > 0U) {
                translated.soft_path_sub_path = std::span<const std::uint8_t>(
                    node.value.soft_path.sub_path, node.value.soft_path.sub_path_length);
            }
            break;
        default:
            break;
        }
        result.push_back(std::move(translated));
    }
    return result;
}

static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::numeric) ==
              UASSET_TYPED_CONTAINER_NUMERIC);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::array) ==
              UASSET_TYPED_CONTAINER_ARRAY);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::set) ==
              UASSET_TYPED_CONTAINER_SET);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::map) ==
              UASSET_TYPED_CONTAINER_MAP);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::optional) ==
              UASSET_TYPED_CONTAINER_OPTIONAL);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::map_pair) ==
              UASSET_TYPED_CONTAINER_MAP_PAIR);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::boolean) ==
              UASSET_TYPED_CONTAINER_BOOL);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::name) ==
              UASSET_TYPED_CONTAINER_NAME);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::fstring) ==
              UASSET_TYPED_CONTAINER_FSTRING);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::byte) ==
              UASSET_TYPED_CONTAINER_BYTE);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::enum_value) ==
              UASSET_TYPED_CONTAINER_ENUM);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::object) ==
              UASSET_TYPED_CONTAINER_OBJECT);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::soft_path) ==
              UASSET_TYPED_CONTAINER_SOFT_PATH);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerValueKind::structure) ==
              UASSET_TYPED_CONTAINER_STRUCT);
static_assert(container_detail::GStepFlagByteEnum == UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM);
static_assert(container_detail::GStepFlagOverrideRecord ==
              UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD);
static_assert(container_detail::GStepFlagOverrideOmitShadowed ==
              UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED);
static_assert(container_detail::GStepFlagLegacyInnerTag ==
              UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG);
static_assert(container_detail::GValueFlagSetRemoval == UASSET_TYPED_CONTAINER_NODE_SET_REMOVAL);
static_assert(container_detail::GValueFlagMapRemoval == UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL);
static_assert(container_detail::GValueFlagMapReplaceSentinel ==
              UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL);
static_assert(container_detail::GValueFlagOverrideDelta ==
              UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA);
static_assert(container_detail::GValueFlagOverrideRemoved ==
              UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED);
static_assert(container_detail::GValueFlagOverrideModified ==
              UASSET_TYPED_CONTAINER_NODE_OVERRIDE_MODIFIED);
static_assert(container_detail::GValueFlagOverrideShadowed ==
              UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED);
static_assert(container_detail::GValueFlagOverrideAdded ==
              UASSET_TYPED_CONTAINER_NODE_OVERRIDE_ADDED);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerEditOperation::replace_root) ==
              UASSET_TYPED_CONTAINER_EDIT_REPLACE_ROOT);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerEditOperation::insert) ==
              UASSET_TYPED_CONTAINER_EDIT_INSERT);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerEditOperation::remove) ==
              UASSET_TYPED_CONTAINER_EDIT_REMOVE);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerEditOperation::replace) ==
              UASSET_TYPED_CONTAINER_EDIT_REPLACE);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerEditOperation::resize) ==
              UASSET_TYPED_CONTAINER_EDIT_RESIZE);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerEditOperation::clear) ==
              UASSET_TYPED_CONTAINER_EDIT_CLEAR);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerEditOperation::optional_set) ==
              UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_SET);
static_assert(
    static_cast<std::uint32_t>(container_detail::ContainerEditOperation::optional_unset) ==
    UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET);
static_assert(static_cast<std::uint32_t>(container_detail::ContainerEditFlag::removal_list) ==
              UASSET_TYPED_CONTAINER_EDIT_FLAG_REMOVAL_LIST);

} // namespace libuasset::c_api_detail
