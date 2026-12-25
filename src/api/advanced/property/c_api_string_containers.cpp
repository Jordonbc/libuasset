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
struct lu_string_container {
    bool byte_swapped;
    std::vector<lu_fixed_container_node_info> nodes;
    std::vector<StoredContainerString> strings;
    std::vector<std::uint8_t> encoded;
};

namespace {

using libuasset::ContainerStringSlot;
using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::commit_container_leaf;
using libuasset::c_api_detail::container_leaf_wire;
using libuasset::c_api_detail::ContainerField;
using libuasset::c_api_detail::ContainerLeafMode;
using libuasset::c_api_detail::find_tagged_container;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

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

lu_status lu_package_read_string_container(const lu_package* package,
                                           const lu_tagged_stream_range* range,
                                           uint32_t property_ordinal,
                                           lu_string_container** out_container, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || range == nullptr || out_container == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and output are required", GSection);
            }
            ValueResult<ContainerField> field = find_tagged_container(
                package->package, *range, property_ordinal, ContainerLeafMode::string);
            if (!field) {
                return set_error(error, field.error());
            }

            std::unique_ptr<lu_string_container> result = std::make_unique<lu_string_container>();
            result->byte_swapped = package->package.byte_swapped;
            result->strings.reserve(field->layout.strings.size());
            result->encoded.reserve(static_cast<std::size_t>(field->layout.string_wire_bytes));
            for (const ContainerStringSlot& slot : field->layout.strings) {
                const std::span<const std::uint8_t> encoded =
                    container_leaf_wire(*field, field->layout.nodes[slot.node_index]);
                if (encoded.empty()) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "FString range exceeds its export", GSection);
                }
                result->strings.push_back(
                    {slot.node_index, slot.form, slot.units, result->encoded.size()});
                result->encoded.insert(result->encoded.end(), encoded.begin(), encoded.end());
            }
            result->nodes = std::move(field->layout.nodes);
            *out_container = result.release();
            return LU_OK;
        },
        GSection);
}

uint32_t lu_string_container_count(const lu_string_container* container) {
    return container != nullptr ? static_cast<uint32_t>(container->nodes.size()) : 0U;
}

lu_status lu_string_container_get(const lu_string_container* container, uint32_t node_index,
                                  lu_string_container_node_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (container == nullptr || node_index >= container->nodes.size() || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid container node or output", GSection);
            }
            lu_string_container_node_info result{};
            result.struct_size = sizeof(result);
            result.layout = container->nodes[node_index];
            if (result.layout.kind == LU_STRING_CONTAINER_FSTRING) {
                const StoredContainerString* string = find_string(container->strings, node_index);
                if (string == nullptr) {
                    return tagged_error(error, LU_ERROR_INTERNAL,
                                        "FString metadata was not materialized", GSection);
                }
                result.string_form = string->form;
                result.string_units = string->units;
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected string container node read failure");
}

lu_status lu_string_container_get_fstring_wire(const lu_string_container* container,
                                               uint32_t node_index,
                                               lu_container_fstring_wire_view* out,
                                               lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (container == nullptr || node_index >= container->nodes.size() || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid container node or output", GSection);
            }
            const StoredContainerString* string = find_string(container->strings, node_index);
            if (string == nullptr) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Node is not a standard FString", GSection);
            }
            const std::uint64_t size = container->nodes[node_index].value_size;
            if (string->offset > container->encoded.size() ||
                size > container->encoded.size() - string->offset) {
                return tagged_error(error, LU_ERROR_INTERNAL, "FString snapshot range is invalid",
                                    GSection);
            }
            const std::uint8_t* data = container->encoded.data() + string->offset;
            *out = {data, static_cast<std::size_t>(size),
                    static_cast<std::uint8_t>(container->byte_swapped)};
            return LU_OK;
        },
        GSection, "Unexpected string container FString wire read failure");
}

void lu_string_container_release(lu_string_container* container) {
    delete container;
}

lu_status lu_package_set_string_container_fstring(lu_package* package,
                                                  const lu_tagged_stream_range* range,
                                                  uint32_t property_ordinal, uint32_t node_index,
                                                  const lu_fstring_value* replacement,
                                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || range == nullptr || replacement == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and replacement are required", GSection);
            }
            Package& source = package->package;
            const ValueResult<ContainerField> field =
                find_tagged_container(source, *range, property_ordinal, ContainerLeafMode::string);
            if (!field) {
                return set_error(error, field.error());
            }
            if (node_index >= field->layout.nodes.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Container node index is out of range", GSection);
            }
            const lu_fixed_container_node_info& node = field->layout.nodes[node_index];
            const ContainerStringSlot* string = find_string(field->layout.strings, node_index);
            if (string == nullptr || (node.flags & LU_FIXED_CONTAINER_LEAF_EDITABLE) == 0U) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Only non-identity FString leaves can be edited", GSection);
            }

            lu_fstring_view replacement_view{};
            const lu_status inspected = lu_fstring_get_view(replacement, &replacement_view, error);
            if (inspected != LU_OK) {
                return inspected;
            }
            if (replacement_view.form != string->form || replacement_view.units != string->units) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "FString replacement must preserve its form and wire width",
                                    GSection);
            }
            std::uint8_t* bytes = nullptr;
            std::size_t size = 0U;
            const lu_status encoded = lu_fstring_encode(
                replacement, static_cast<std::uint8_t>(source.byte_swapped), &bytes, &size, error);
            if (encoded != LU_OK) {
                return encoded;
            }
            const std::unique_ptr<std::uint8_t, decltype(&lu_buffer_release)> owner(
                bytes, lu_buffer_release);
            return commit_container_leaf(source, *range, *field, node, {bytes, size}, error);
        },
        GSection);
}

lu_status lu_package_set_string_container_fixed_leaf(lu_package* package,
                                                     const lu_tagged_stream_range* range,
                                                     uint32_t property_ordinal, uint32_t node_index,
                                                     const lu_fixed_container_leaf* replacement,
                                                     lu_error* error) {
    return libuasset::c_api_detail::set_fixed_container_leaf(package, range, property_ordinal,
                                                             node_index, replacement, error,
                                                             ContainerLeafMode::string);
}
