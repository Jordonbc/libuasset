// SPDX-License-Identifier: MPL-2.0

#include "property/property_values_detail.h"

#include <cstddef>
#include <string>

namespace libuasset::value_detail {

Error descriptor_error(const char* message) {
    return make_error(ErrorCategory::invalid_argument, message, GDescriptorSection);
}

bool bounded_descriptor_type_name(const char* text, std::string_view& out) noexcept {
    if (text == nullptr) {
        return false;
    }
    for (std::size_t index = 0U; index <= GMaxTypeNameBytes; ++index) {
        if (text[index] == '\0') {
            if (index == 0U) {
                return false;
            }
            out = std::string_view(text, index);
            return true;
        }
    }
    return false;
}

namespace {

Error invalid_descriptor(const char* message) {
    return descriptor_error(message);
}

Status parse_node(const ValueTypeDescriptor& descriptor, std::size_t depth, std::size_t& node_count,
                  const ParseLimits& limits, PropertyTypeSpec& out) {
    const std::size_t configured_depth = effective_max_nesting_depth(limits);
    const std::size_t max_depth =
        configured_depth < GMaxDescriptorDepth ? configured_depth : GMaxDescriptorDepth;
    const std::size_t configured_nodes = effective_max_type_tree_nodes(limits);
    const std::size_t max_nodes =
        configured_nodes < GMaxDescriptorNodes ? configured_nodes : GMaxDescriptorNodes;
    if (depth > max_depth) {
        return std::unexpected(invalid_descriptor("Destination type descriptor is too deep"));
    }
    if (node_count >= max_nodes) {
        return std::unexpected(
            invalid_descriptor("Destination type descriptor has too many nodes"));
    }
    ++node_count;
    if (descriptor.type_name.empty() || descriptor.type_name.size() > GMaxTypeNameBytes) {
        return std::unexpected(invalid_descriptor("Destination type name is invalid"));
    }
    out.name.assign(descriptor.type_name);
    out.legacy = descriptor.legacy;
    if (descriptor.children.size() > GMaxDescriptorChildren) {
        return std::unexpected(invalid_descriptor("Destination type has too many children"));
    }
    out.children.resize(descriptor.children.size());
    for (std::size_t index = 0U; index < descriptor.children.size(); ++index) {
        const Status child = parse_node(descriptor.children[index], depth + 1U, node_count, limits,
                                        out.children[index]);
        if (!child) {
            return child;
        }
    }
    return {};
}

} // namespace

ValueResult<PropertyTypeSpec> parse_value_type_descriptor(const ValueTypeDescriptor& descriptor,
                                                          const ParseLimits& limits) {
    PropertyTypeSpec root;
    std::size_t nodes = 0U;
    const Status status = parse_node(descriptor, 0U, nodes, limits, root);
    if (!status) {
        return std::unexpected(status.error());
    }
    return root;
}

} // namespace libuasset::value_detail
