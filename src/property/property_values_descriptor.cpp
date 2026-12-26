#include "property/property_values_detail.h"

#include <cstddef>
#include <string>

#include <libuasset/advanced/property/value_convert.h>

namespace libuasset::value_detail {
namespace {

constexpr const char* GDescriptorSection = "property-type-descriptor";
constexpr std::size_t GMaxDescriptorDepth = 32U;
constexpr std::size_t GMaxDescriptorNodes = 4096U;
constexpr std::size_t GMaxTypeNameBytes = 256U;
constexpr std::uint32_t GMaxDescriptorChildren = 8U;

Error invalid_descriptor(const char* message) {
    return make_error(ErrorCategory::invalid_argument, message, GDescriptorSection);
}

bool read_type_name(const char* text, std::string& out) {
    if (text == nullptr) {
        return false;
    }
    out.clear();
    for (std::size_t index = 0; index <= GMaxTypeNameBytes; ++index) {
        const char value = text[index];
        if (value == '\0') {
            return !out.empty();
        }
        out.push_back(value);
    }
    return false;
}

Status parse_node(const uasset_value_type_desc* descriptor, std::size_t depth, std::size_t& node_count,
                  const ParseLimits& limits, PropertyTypeSpec& out) {
    if (descriptor == nullptr) {
        return std::unexpected(invalid_descriptor("Destination type descriptor is NULL"));
    }
    if (descriptor->struct_size != 0U && descriptor->struct_size < sizeof(uasset_value_type_desc)) {
        return std::unexpected(invalid_descriptor("uasset_value_type_desc.struct_size is too small"));
    }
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
    if (!read_type_name(descriptor->type_name, out.name)) {
        return std::unexpected(invalid_descriptor("Destination type name is invalid"));
    }
    out.legacy = descriptor->legacy != 0U;
    if (descriptor->child_count > GMaxDescriptorChildren) {
        return std::unexpected(invalid_descriptor("Destination type has too many children"));
    }
    if (descriptor->child_count != 0U && descriptor->children == nullptr) {
        return std::unexpected(invalid_descriptor("Destination type children are NULL"));
    }
    out.children.resize(descriptor->child_count);
    for (std::uint32_t index = 0; index < descriptor->child_count; ++index) {
        const Status child = parse_node(&descriptor->children[index], depth + 1U, node_count,
                                        limits, out.children[index]);
        if (!child) {
            return child;
        }
    }
    return {};
}

} // namespace

ValueResult<PropertyTypeSpec> parse_value_type_descriptor(const ::uasset_value_type_desc* descriptor,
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
