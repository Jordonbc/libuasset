// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/string_containers.h>

#include <algorithm>
#include <memory>
#include <utility>

#include "api/common/c_api_numeric_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/container_tag_access.h"

static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::numeric) ==
              UASSET_FIXED_CONTAINER_NUMERIC);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::array) ==
              UASSET_FIXED_CONTAINER_ARRAY);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::set) ==
              UASSET_FIXED_CONTAINER_SET);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::map) ==
              UASSET_FIXED_CONTAINER_MAP);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::optional) ==
              UASSET_FIXED_CONTAINER_OPTIONAL);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::map_pair) ==
              UASSET_FIXED_CONTAINER_MAP_PAIR);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::boolean) ==
              UASSET_FIXED_CONTAINER_BOOL);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::name) ==
              UASSET_FIXED_CONTAINER_NAME);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeKind::fstring) ==
              UASSET_STRING_CONTAINER_FSTRING);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::root) ==
              UASSET_CONTAINER_ROOT);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::array_element) ==
              UASSET_CONTAINER_ARRAY_ELEMENT);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::set_removal) ==
              UASSET_CONTAINER_SET_REMOVAL);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::set_element) ==
              UASSET_CONTAINER_SET_ELEMENT);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::map_removal) ==
              UASSET_CONTAINER_MAP_REMOVAL);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::map_entry) ==
              UASSET_CONTAINER_MAP_ENTRY);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::map_key) ==
              UASSET_CONTAINER_MAP_KEY);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::map_value) ==
              UASSET_CONTAINER_MAP_VALUE);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeRole::optional_value) ==
              UASSET_CONTAINER_OPTIONAL_VALUE);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeFlag::optional_present) ==
              UASSET_FIXED_CONTAINER_OPTIONAL_PRESENT);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeFlag::map_replaces_defaults) ==
              UASSET_FIXED_CONTAINER_MAP_REPLACES_DEFAULTS);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerNodeFlag::leaf_editable) ==
              UASSET_FIXED_CONTAINER_LEAF_EDITABLE);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerStringForm::empty) ==
              UASSET_FSTRING_EMPTY);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerStringForm::ansi) ==
              UASSET_FSTRING_ANSI);
static_assert(static_cast<std::uint32_t>(libuasset::ContainerStringForm::utf16) ==
              UASSET_FSTRING_UTF16);

/** One validated string's metadata and offset in the owned encoded buffer. */
struct StoredContainerString {
    std::uint32_t node_index;
    std::uint32_t form;
    std::uint64_t units;
    std::size_t offset;
};

/** Immutable after publication. Holds only its own metadata and exact string bytes. */
struct uasset_string_container {
    bool byte_swapped;
    std::vector<uasset_fixed_container_node_info> nodes;
    std::vector<StoredContainerString> strings;
    std::vector<std::uint8_t> encoded;
};

namespace {

using libuasset::commit_container_leaf;
using libuasset::container_leaf_wire;
using libuasset::ContainerField;
using libuasset::ContainerLeafMode;
using libuasset::ContainerNode;
using libuasset::ContainerStringSlot;
using libuasset::find_tagged_container;
using libuasset::Package;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::c_api_detail::translate_tagged_range;

constexpr const char* GSection = "string-container";

/** Both parsed and owned records are monotonically sorted by depth-first node index. */
template <typename Entry>
const Entry* find_string(const std::vector<Entry>& strings, std::uint32_t index) {
    const typename std::vector<Entry>::const_iterator found = std::lower_bound(
        strings.begin(), strings.end(), index,
        [](const Entry& entry, std::uint32_t wanted) { return entry.node_index < wanted; });
    return found != strings.end() && found->node_index == index ? &*found : nullptr;
}

} // namespace

uasset_status uasset_package_read_string_container(const uasset_package* package,
                                                   const uasset_tagged_stream_range* range,
                                                   uint32_t property_ordinal,
                                                   uasset_string_container** out_container,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out_container == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and output are required", GSection);
            }
            ValueResult<ContainerField> field =
                find_tagged_container(package->package, translate_tagged_range(*range),
                                      property_ordinal, ContainerLeafMode::string);
            if (!field) {
                return set_error(error, field.error());
            }

            std::unique_ptr<uasset_string_container> result =
                std::make_unique<uasset_string_container>();
            result->byte_swapped = package->package.byte_swapped;
            result->strings.reserve(field->layout.strings.size());
            result->encoded.reserve(static_cast<std::size_t>(field->layout.string_wire_bytes));
            for (const ContainerStringSlot& slot : field->layout.strings) {
                const std::span<const std::uint8_t> encoded =
                    container_leaf_wire(*field, field->layout.nodes[slot.node_index]);
                if (encoded.empty()) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "FString range exceeds its export", GSection);
                }
                result->strings.push_back({slot.node_index, static_cast<std::uint32_t>(slot.form),
                                           slot.units, result->encoded.size()});
                result->encoded.insert(result->encoded.end(), encoded.begin(), encoded.end());
            }
            result->nodes.reserve(field->layout.nodes.size());
            for (const ContainerNode& node : field->layout.nodes) {
                uasset_fixed_container_node_info info{};
                info.struct_size = sizeof(info);
                info.kind = static_cast<std::uint32_t>(node.kind);
                info.role = static_cast<std::uint32_t>(node.role);
                info.flags = node.flags;
                info.parent_index = node.parent_index;
                info.first_child = node.first_child;
                info.next_sibling = node.next_sibling;
                info.child_count = node.child_count;
                info.value_offset = node.value_offset;
                info.value_size = node.value_size;
                info.leaf.kind = static_cast<std::uint32_t>(node.leaf.kind);
                switch (node.leaf.kind) {
                case libuasset::ContainerNodeKind::numeric:
                    info.leaf.value.numeric =
                        libuasset::c_api_detail::public_numeric_value(node.leaf.numeric);
                    break;
                case libuasset::ContainerNodeKind::boolean:
                    info.leaf.value.boolean = node.leaf.boolean;
                    break;
                case libuasset::ContainerNodeKind::name:
                    info.leaf.value.name = {node.leaf.name.index, node.leaf.name.number};
                    break;
                default:
                    break;
                }
                result->nodes.push_back(info);
            }
            *out_container = result.release();
            return UASSET_OK;
        },
        GSection);
}

uint32_t uasset_string_container_count(const uasset_string_container* container) {
    return container != nullptr ? static_cast<uint32_t>(container->nodes.size()) : 0U;
}

uasset_status uasset_string_container_get(const uasset_string_container* container,
                                          uint32_t node_index,
                                          uasset_string_container_node_info* out,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (container == nullptr || node_index >= container->nodes.size() || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid container node or output", GSection);
            }
            uasset_string_container_node_info result{};
            result.struct_size = sizeof(result);
            result.layout = container->nodes[node_index];
            if (result.layout.kind == UASSET_STRING_CONTAINER_FSTRING) {
                const StoredContainerString* string = find_string(container->strings, node_index);
                if (string == nullptr) {
                    return tagged_error(error, UASSET_ERROR_INTERNAL,
                                        "FString metadata was not materialized", GSection);
                }
                result.string_form = static_cast<std::uint32_t>(string->form);
                result.string_units = string->units;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected string container node read failure");
}

uasset_status uasset_string_container_get_fstring_wire(const uasset_string_container* container,
                                                       uint32_t node_index,
                                                       uasset_container_fstring_wire_view* out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (container == nullptr || node_index >= container->nodes.size() || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid container node or output", GSection);
            }
            const StoredContainerString* string = find_string(container->strings, node_index);
            if (string == nullptr) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Node is not a standard FString", GSection);
            }
            const std::uint64_t size = container->nodes[node_index].value_size;
            if (string->offset > container->encoded.size() ||
                size > container->encoded.size() - string->offset) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "FString snapshot range is invalid", GSection);
            }
            const std::uint8_t* data = container->encoded.data() + string->offset;
            *out = {data, static_cast<std::size_t>(size),
                    static_cast<std::uint8_t>(container->byte_swapped)};
            return UASSET_OK;
        },
        GSection, "Unexpected string container FString wire read failure");
}

void uasset_string_container_release(uasset_string_container* container) {
    delete container;
}

uasset_status uasset_package_set_string_container_fstring(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    uint32_t node_index, const uasset_fstring_value* replacement, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || replacement == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and replacement are required", GSection);
            }
            Package& source = package->package;
            const ValueResult<ContainerField> field =
                find_tagged_container(source, translate_tagged_range(*range), property_ordinal,
                                      ContainerLeafMode::string);
            if (!field) {
                return set_error(error, field.error());
            }
            if (node_index >= field->layout.nodes.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Container node index is out of range", GSection);
            }
            const ContainerNode& node = field->layout.nodes[node_index];
            const ContainerStringSlot* string = find_string(field->layout.strings, node_index);
            if (string == nullptr ||
                (node.flags &
                 static_cast<std::uint32_t>(libuasset::ContainerNodeFlag::leaf_editable)) == 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Only non-identity FString leaves can be edited", GSection);
            }

            uasset_fstring_view replacement_view{};
            const uasset_status inspected =
                uasset_fstring_get_view(replacement, &replacement_view, error);
            if (inspected != UASSET_OK) {
                return inspected;
            }
            if (replacement_view.form != static_cast<std::uint32_t>(string->form) ||
                replacement_view.units != string->units) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "FString replacement must preserve its form and wire width",
                                    GSection);
            }
            std::uint8_t* bytes = nullptr;
            std::size_t size = 0U;
            const uasset_status encoded = uasset_fstring_encode(
                replacement, static_cast<std::uint8_t>(source.byte_swapped), &bytes, &size, error);
            if (encoded != UASSET_OK) {
                return encoded;
            }
            const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> owner(
                bytes, uasset_buffer_release);
            const Status committed = commit_container_leaf(source, translate_tagged_range(*range),
                                                           *field, node, {bytes, size});
            return committed ? UASSET_OK : set_error(error, committed.error());
        },
        GSection);
}

uasset_status uasset_package_set_string_container_fixed_leaf(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    uint32_t node_index, const uasset_fixed_container_leaf* replacement, uasset_error* error) {
    return libuasset::c_api_detail::set_fixed_container_leaf(package, range, property_ordinal,
                                                             node_index, replacement, error,
                                                             ContainerLeafMode::string);
}
