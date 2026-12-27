// SPDX-License-Identifier: MPL-2.0

#include "property/property_values_convert_internal.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GConvertSection = "property-convert";

/** Converts a map pair node with explicit stored/destination key/value types. */
Status convert_map_pair(ConvertContext const& context, std::uint32_t pair_index,
                        const PropertyTypeSpec& stored_key, const PropertyTypeSpec& stored_value,
                        const PropertyTypeSpec& destination_key,
                        const PropertyTypeSpec& destination_value, std::size_t depth,
                        bool& any_changed) {
    const DecodedValueNode& pair = context.document.nodes[pair_index];
    std::uint32_t child = pair.first_child;
    while (child != GValueNoIndex) {
        const std::uint32_t next = context.document.nodes[child].next_sibling;
        const std::uint32_t role = context.document.nodes[child].role;
        if (role == GValueRoleMapKey) {
            bool converted = false;
            const Status status =
                convert_node(context, child, stored_key, destination_key, depth, converted);
            if (!status) {
                return status;
            }
            any_changed = any_changed || converted;
        } else if (role == GValueRoleMapValue) {
            bool converted = false;
            const Status status =
                convert_node(context, child, stored_value, destination_value, depth, converted);
            if (!status) {
                return status;
            }
            any_changed = any_changed || converted;
        }
        child = next;
    }
    return {};
}

} // namespace

Status convert_container_node(ConvertContext const& context, std::uint32_t node_index,
                              const PropertyTypeSpec& stored, const PropertyTypeSpec& destination,
                              std::size_t depth, bool& changed) {
    if (depth > effective_max_value_depth(context.limits)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Conversion nesting exceeds the depth limit",
                                          GConvertSection));
    }
    if (stored.children.size() != destination.children.size()) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Container type tree shape mismatch requires schema",
                                          GConvertSection));
    }
    DecodedValueNode& root = context.document.nodes[node_index];
    std::uint32_t child = root.first_child;
    while (child != GValueNoIndex) {
        const std::uint32_t next = context.document.nodes[child].next_sibling;
        const DecodedValueNode& section = context.document.nodes[child];
        const std::uint32_t role = section.role;
        const bool override_role =
            role == GValueRoleOverrideReplaced || role == GValueRoleOverrideRemoved ||
            role == GValueRoleOverrideModified || role == GValueRoleOverrideShadowed ||
            role == GValueRoleOverrideAdded;
        if (stored.name == "MapProperty") {
            if (role == GValueRoleMapRemoval) {
                bool converted = false;
                const Status status = convert_node(context, child, stored.children[0],
                                                   destination.children[0], depth + 1U, converted);
                if (!status) {
                    return status;
                }
                changed = changed || converted;
            } else if (role == GValueRoleMapEntry) {
                bool converted = false;
                const Status status = convert_map_pair(
                    context, child, stored.children[0], stored.children[1], destination.children[0],
                    destination.children[1], depth + 1U, converted);
                if (!status) {
                    return status;
                }
                changed = changed || converted;
            } else if (role == GValueRoleOverrideRemoved) {
                std::uint32_t key_child = section.first_child;
                while (key_child != GValueNoIndex) {
                    const std::uint32_t key_next = context.document.nodes[key_child].next_sibling;
                    bool converted = false;
                    const Status status =
                        convert_node(context, key_child, stored.children[0],
                                     destination.children[0], depth + 1U, converted);
                    if (!status) {
                        return status;
                    }
                    changed = changed || converted;
                    key_child = key_next;
                }
            } else if (override_role && section.kind == GValueKindMap) {
                std::uint32_t pair_child = section.first_child;
                while (pair_child != GValueNoIndex) {
                    const std::uint32_t pair_next = context.document.nodes[pair_child].next_sibling;
                    bool converted = false;
                    const Status status = convert_map_pair(
                        context, pair_child, stored.children[0], stored.children[1],
                        destination.children[0], destination.children[1], depth + 1U, converted);
                    if (!status) {
                        return status;
                    }
                    changed = changed || converted;
                    pair_child = pair_next;
                }
            }
        } else if (override_role && section.kind == GValueKindArray) {
            std::uint32_t element = section.first_child;
            while (element != GValueNoIndex) {
                const std::uint32_t element_next = context.document.nodes[element].next_sibling;
                bool converted = false;
                const Status status = convert_node(context, element, stored.children[0],
                                                   destination.children[0], depth + 1U, converted);
                if (!status) {
                    return status;
                }
                changed = changed || converted;
                element = element_next;
            }
        } else {
            bool converted = false;
            const Status status = convert_node(context, child, stored.children[0],
                                               destination.children[0], depth + 1U, converted);
            if (!status) {
                return status;
            }
            changed = changed || converted;
        }
        child = next;
    }
    return {};
}

} // namespace libuasset::value_detail
