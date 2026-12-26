#include <libuasset/advanced/property/string_containers.h>

#include <algorithm>
#include <memory>
#include <utility>

#include "api/common/c_api_tagged_internal.h"
#include "property/container_tag_access.h"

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

using libuasset::ContainerField;
using libuasset::ContainerLeafMode;
using libuasset::ContainerStringSlot;
using libuasset::Package;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::commit_container_leaf;
using libuasset::container_leaf_wire;
using libuasset::find_tagged_container;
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
                                           uasset_string_container** out_container, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out_container == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and output are required", GSection);
            }
            ValueResult<ContainerField> field = find_tagged_container(
                package->package, translate_tagged_range(*range), property_ordinal, ContainerLeafMode::string);
            if (!field) {
                return set_error(error, field.error());
            }

            std::unique_ptr<uasset_string_container> result = std::make_unique<uasset_string_container>();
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
                result->strings.push_back(
                    {slot.node_index, slot.form, slot.units, result->encoded.size()});
                result->encoded.insert(result->encoded.end(), encoded.begin(), encoded.end());
            }
            result->nodes = std::move(field->layout.nodes);
            *out_container = result.release();
            return UASSET_OK;
        },
        GSection);
}

uint32_t uasset_string_container_count(const uasset_string_container* container) {
    return container != nullptr ? static_cast<uint32_t>(container->nodes.size()) : 0U;
}

uasset_status uasset_string_container_get(const uasset_string_container* container, uint32_t node_index,
                                  uasset_string_container_node_info* out, uasset_error* error) {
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
                result.string_form = string->form;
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
                return tagged_error(error, UASSET_ERROR_INTERNAL, "FString snapshot range is invalid",
                                    GSection);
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

uasset_status uasset_package_set_string_container_fstring(uasset_package* package,
                                                  const uasset_tagged_stream_range* range,
                                                  uint32_t property_ordinal, uint32_t node_index,
                                                  const uasset_fstring_value* replacement,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || replacement == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and replacement are required", GSection);
            }
            Package& source = package->package;
            const ValueResult<ContainerField> field =
                find_tagged_container(source, translate_tagged_range(*range), property_ordinal, ContainerLeafMode::string);
            if (!field) {
                return set_error(error, field.error());
            }
            if (node_index >= field->layout.nodes.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Container node index is out of range", GSection);
            }
            const uasset_fixed_container_node_info& node = field->layout.nodes[node_index];
            const ContainerStringSlot* string = find_string(field->layout.strings, node_index);
            if (string == nullptr || (node.flags & UASSET_FIXED_CONTAINER_LEAF_EDITABLE) == 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Only non-identity FString leaves can be edited", GSection);
            }

            uasset_fstring_view replacement_view{};
            const uasset_status inspected = uasset_fstring_get_view(replacement, &replacement_view, error);
            if (inspected != UASSET_OK) {
                return inspected;
            }
            if (replacement_view.form != string->form || replacement_view.units != string->units) {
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
            const Status committed = commit_container_leaf(
source, translate_tagged_range(*range), *field, node, {bytes, size});
return committed ? UASSET_OK : set_error(error, committed.error());
        },
        GSection);
}

uasset_status uasset_package_set_string_container_fixed_leaf(uasset_package* package,
                                                     const uasset_tagged_stream_range* range,
                                                     uint32_t property_ordinal, uint32_t node_index,
                                                     const uasset_fixed_container_leaf* replacement,
                                                     uasset_error* error) {
    return libuasset::c_api_detail::set_fixed_container_leaf(package, range, property_ordinal,
                                                             node_index, replacement, error,
                                                             ContainerLeafMode::string);
}
