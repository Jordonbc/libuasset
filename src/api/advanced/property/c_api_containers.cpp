// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/fixed_containers.h>

#include <memory>
#include <utility>

#include "api/common/c_api_numeric_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/container_tag_access.h"

namespace {

using libuasset::ContainerLeaf;
using libuasset::ContainerNode;

uasset_fixed_container_node_info public_node(const ContainerNode& node) noexcept {
    uasset_fixed_container_node_info result{};
    result.struct_size = sizeof(result);
    result.kind = static_cast<std::uint32_t>(node.kind);
    result.role = static_cast<std::uint32_t>(node.role);
    result.flags = node.flags;
    result.parent_index = node.parent_index;
    result.first_child = node.first_child;
    result.next_sibling = node.next_sibling;
    result.child_count = node.child_count;
    result.value_offset = node.value_offset;
    result.value_size = node.value_size;
    result.leaf.kind = static_cast<std::uint32_t>(node.leaf.kind);
    switch (node.leaf.kind) {
    case libuasset::ContainerNodeKind::numeric:
        result.leaf.value.numeric =
            libuasset::c_api_detail::public_numeric_value(node.leaf.numeric);
        break;
    case libuasset::ContainerNodeKind::boolean:
        result.leaf.value.boolean = node.leaf.boolean;
        break;
    case libuasset::ContainerNodeKind::name:
        result.leaf.value.name = {node.leaf.name.index, node.leaf.name.number};
        break;
    default:
        break;
    }
    return result;
}

} // namespace

/** Immutable, owned copy of the decoded fixed-container node list. */
struct uasset_fixed_container {
    std::vector<uasset_fixed_container_node_info> nodes;
};

namespace {

using libuasset::ContainerField;
using libuasset::ContainerLeafKind;
using libuasset::ContainerLeafMode;
using libuasset::ContainerLeafValue;
using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::set_fixed_container_leaf;
using libuasset::c_api_detail::tagged_error;
using libuasset::c_api_detail::translate_tagged_range;

constexpr const char* GSection = "numeric-container";

/** Converts the public union into the private replacement value before validation. */
ContainerLeafValue convert_leaf(const uasset_fixed_container_leaf& replacement) {
    ContainerLeafValue value{};
    switch (replacement.kind) {
    case UASSET_FIXED_CONTAINER_NUMERIC:
        value.kind = ContainerLeafKind::numeric;
        value.numeric =
            libuasset::c_api_detail::numeric_value_from_public(replacement.value.numeric);
        break;
    case UASSET_FIXED_CONTAINER_BOOL:
        value.kind = ContainerLeafKind::boolean;
        value.boolean = replacement.value.boolean;
        break;
    case UASSET_FIXED_CONTAINER_NAME:
        value.kind = ContainerLeafKind::name;
        value.name = {replacement.value.name.index, replacement.value.name.number};
        break;
    default:
        break;
    }
    return value;
}

} // namespace

namespace libuasset::c_api_detail {

uasset_status set_fixed_container_leaf(uasset_package* package,
                                       const uasset_tagged_stream_range* range,
                                       std::uint32_t ordinal, std::uint32_t node_index,
                                       const uasset_fixed_container_leaf* replacement,
                                       uasset_error* error, ContainerLeafMode mode) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || replacement == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and replacement are required", GSection);
            }
            Package& source = package->package;
            const libuasset::Status replaced = libuasset::replace_fixed_container_leaf(
                source, translate_tagged_range(*range), ordinal, node_index,
                convert_leaf(*replacement), mode);
            return replaced ? UASSET_OK : set_error(error, replaced.error());
        },
        GSection);
}

} // namespace libuasset::c_api_detail

uasset_status uasset_package_read_fixed_container(const uasset_package* package,
                                                  const uasset_tagged_stream_range* range,
                                                  uint32_t property_ordinal,
                                                  uasset_fixed_container** out_container,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out_container == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and output are required", GSection);
            }
            ValueResult<ContainerField> field =
                libuasset::find_tagged_container(package->package, translate_tagged_range(*range),
                                                 property_ordinal, ContainerLeafMode::fixed);
            if (!field) {
                return set_error(error, field.error());
            }
            std::unique_ptr<uasset_fixed_container> result =
                std::make_unique<uasset_fixed_container>();
            result->nodes.reserve(field->layout.nodes.size());
            for (const ContainerNode& node : field->layout.nodes)
                result->nodes.push_back(public_node(node));
            *out_container = result.release();
            return UASSET_OK;
        },
        GSection);
}

uint32_t uasset_fixed_container_count(const uasset_fixed_container* container) {
    return container != nullptr ? static_cast<uint32_t>(container->nodes.size()) : 0U;
}

uasset_status uasset_fixed_container_get(const uasset_fixed_container* container,
                                         uint32_t node_index, uasset_fixed_container_node_info* out,
                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (container == nullptr || node_index >= container->nodes.size() || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid container node or output", GSection);
            }
            *out = container->nodes[node_index];
            return UASSET_OK;
        },
        GSection, "Unexpected fixed container node read failure");
}

void uasset_fixed_container_release(uasset_fixed_container* container) {
    delete container;
}

uasset_status uasset_package_set_fixed_container_leaf(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    uint32_t node_index, const uasset_fixed_container_leaf* replacement, uasset_error* error) {
    return set_fixed_container_leaf(package, range, property_ordinal, node_index, replacement,
                                    error, ContainerLeafMode::fixed);
}
