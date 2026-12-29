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
ValueResult<std::vector<std::uint8_t>> translate_fstring_wire(const uasset_fstring_value* value,
                                                              bool swapped);

/** Translates a public unary schema step kind into the private container kind. */
inline container_detail::ContainerValueKind translate_unary_kind(std::uint32_t kind) noexcept {
    return static_cast<container_detail::ContainerValueKind>(kind);
}

/** Translates public unary schema steps into the private container model. */
std::vector<container_detail::UnaryContainerSchemaStep>
translate_unary_schema(std::span<const uasset_container_write_schema_step> schema);

/** Translates flat public value nodes into the private container model. */
ValueResult<std::vector<container_detail::UnaryContainerValueNode>>
translate_unary_nodes(std::span<const uasset_container_write_node> nodes, bool swapped);

/** Translates public FName references into the private name model. */
std::vector<NameRef> translate_name_refs(std::span<const uasset_name_ref> names);

/** Copies public legacy-tag metadata onto the private schema step. */
void translate_legacy_tag(const uasset_typed_container_legacy_tag& tag,
                          container_detail::ContainerSchemaStep& translated);

/** Translates one public struct codec descriptor into the private callback contract. */
container_detail::ContainerStructCodec
translate_struct_codec(const uasset_typed_container_struct_codec& codec);

/** Translates one public typed-container schema step into the private step model. */
container_detail::ContainerSchemaStep
translate_container_schema_step(const uasset_typed_container_schema_step& step);

/** Translates public typed-container schema steps into private steps. */
std::vector<container_detail::ContainerSchemaStep>
translate_container_schema(std::span<const uasset_typed_container_schema_step> steps);

/** Translates public typed-container value nodes into private nodes. */
ValueResult<std::vector<container_detail::ContainerNodeValue>>
translate_container_nodes(std::span<const uasset_typed_container_node> nodes, bool swapped);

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
