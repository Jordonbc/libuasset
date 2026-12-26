#include "property/container_value_encode.h"

#include <limits>
#include <utility>
#include <vector>

namespace libuasset::container_detail {
namespace {

constexpr std::uint32_t GAllowedEditFlags = UASSET_TYPED_CONTAINER_EDIT_FLAG_REMOVAL_LIST;

bool is_container(std::uint32_t kind) noexcept {
    return kind == UASSET_TYPED_CONTAINER_ARRAY || kind == UASSET_TYPED_CONTAINER_SET ||
           kind == UASSET_TYPED_CONTAINER_MAP || kind == UASSET_TYPED_CONTAINER_OPTIONAL;
}

/** Locates a node by depth-first pre-order index, tracking its schema. */
bool locate(Value& value, const TypeSpec* spec, std::uint32_t target, std::uint32_t& next,
            Value*& out_value, const TypeSpec*& out_spec) {
    if (next == target) {
        out_value = &value;
        out_spec = spec;
        return true;
    }
    ++next;
    if (spec == nullptr || !is_container(spec->kind)) {
        return false;
    }
    if (spec->kind == UASSET_TYPED_CONTAINER_MAP) {
        for (Value& child : value.children) {
            if (child.kind == UASSET_TYPED_CONTAINER_MAP_PAIR) {
                if (next == target) {
                    out_value = &child;
                    out_spec = nullptr;
                    return true;
                }
                ++next;
                if (locate(child.children[0], &spec->children[0], target, next, out_value,
                           out_spec)) {
                    return true;
                }
                if (locate(child.children[1], &spec->children[1], target, next, out_value,
                           out_spec)) {
                    return true;
                }
            } else if (locate(child, &spec->children[0], target, next, out_value, out_spec)) {
                return true;
            }
        }
        return false;
    }
    for (Value& child : value.children) {
        if (locate(child, &spec->children[0], target, next, out_value, out_spec)) {
            return true;
        }
    }
    return false;
}

Status build_map_pair_unit(const TypeSpec& map_type, std::span<const uasset_typed_container_node> nodes,
                           Value& out) {
    if (nodes.empty() || nodes[0].kind != UASSET_TYPED_CONTAINER_MAP_PAIR ||
        nodes[0].child_count != 2U || nodes[0].flags != 0U || nodes[0].member_flags != 0U) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Map entry value must be a two-child MAP_PAIR"));
    }
    std::size_t key_consumed = 0U;
    Value key;
    Status status = build_value_prefix(map_type.children[0], nodes.subspan(1U), key, key_consumed);
    if (!status)
        return status;
    if (1U + key_consumed >= nodes.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Map entry is missing its value"));
    }
    Value mapped;
    std::size_t value_consumed = 0U;
    status = build_value_prefix(map_type.children[1], nodes.subspan(1U + key_consumed), mapped,
                                value_consumed);
    if (!status)
        return status;
    if (1U + key_consumed + value_consumed != nodes.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Map entry has extra value nodes"));
    }
    if (key.member_flags != 0U || mapped.member_flags != 0U) {
        return std::unexpected(container_error(
            ErrorCategory::invalid_argument, "Map entry key and value cannot carry member flags"));
    }
    out = Value{};
    out.kind = UASSET_TYPED_CONTAINER_MAP_PAIR;
    out.flags = 0U;
    out.member_flags = 0U;
    out.children.push_back(std::move(key));
    out.children.push_back(std::move(mapped));
    return {};
}

Status check_resize_count(const Context& context, std::uint32_t count) {
    if (count > context.limits.max_container_elements || count > context.limits.max_nodes) {
        return std::unexpected(
            container_error(ErrorCategory::unsupported_operation,
                            "Container resize exceeds its configured element or node budget"));
    }
    return {};
}

void split_set(Value& target, std::vector<Value>& removals, std::vector<Value>& elements) {
    removals.reserve(target.children.size());
    elements.reserve(target.children.size());
    for (Value& child : target.children) {
        if (child.member_flags == UASSET_TYPED_CONTAINER_NODE_SET_REMOVAL) {
            removals.push_back(std::move(child));
        } else {
            elements.push_back(std::move(child));
        }
    }
}

void join_set(Value& target, std::vector<Value>& removals, std::vector<Value>& elements) {
    target.children.clear();
    target.children.reserve(removals.size() + elements.size());
    for (Value& child : removals)
        target.children.push_back(std::move(child));
    for (Value& child : elements)
        target.children.push_back(std::move(child));
}

void split_map(Value& target, std::vector<Value>& removals, std::vector<Value>& pairs) {
    removals.reserve(target.children.size());
    pairs.reserve(target.children.size());
    for (Value& child : target.children) {
        if (child.kind == UASSET_TYPED_CONTAINER_MAP_PAIR) {
            pairs.push_back(std::move(child));
        } else {
            removals.push_back(std::move(child));
        }
    }
}

void join_map(Value& target, std::vector<Value>& removals, std::vector<Value>& pairs) {
    target.children.clear();
    target.children.reserve(removals.size() + pairs.size());
    for (Value& child : removals)
        target.children.push_back(std::move(child));
    for (Value& child : pairs)
        target.children.push_back(std::move(child));
}

Status apply_array(Value& target, const TypeSpec& spec, std::uint32_t operation,
                   std::uint32_t position, std::uint32_t edit_flags,
                   std::span<const uasset_typed_container_node> new_nodes, const Context& context) {
    if (edit_flags != 0U) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Array edits cannot use a removal-list flag"));
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_CLEAR) {
        if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Clear does not accept value nodes"));
        }
        target.children.clear();
        target.flags = 0U;
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_RESIZE) {
        const Status count_status = check_resize_count(context, position);
        if (!count_status)
            return count_status;
        const std::size_t current = target.children.size();
        if (position > current) {
            Value fill;
            const Status status = build_value_from_nodes(spec.children[0], new_nodes, fill);
            if (!status)
                return status;
            if (fill.member_flags != 0U) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Array element cannot carry member flags"));
            }
            target.children.resize(position, fill);
        } else if (position < current) {
            if (!new_nodes.empty()) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument,
                                    "Shrinking resize does not accept fill value nodes"));
            }
            target.children.resize(position);
        } else if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "No-op resize does not accept value nodes"));
        }
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_INSERT) {
        if (position > target.children.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Insert position is out of range"));
        }
        Value unit;
        const Status status = build_value_from_nodes(spec.children[0], new_nodes, unit);
        if (!status)
            return status;
        if (unit.member_flags != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Array element cannot carry member flags"));
        }
        target.children.insert(target.children.begin() + position, std::move(unit));
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_REMOVE) {
        if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Remove does not accept value nodes"));
        }
        if (position >= target.children.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Remove position is out of range"));
        }
        target.children.erase(target.children.begin() + position);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_REPLACE) {
        if (position >= target.children.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Replace position is out of range"));
        }
        Value unit;
        const Status status = build_value_from_nodes(spec.children[0], new_nodes, unit);
        if (!status)
            return status;
        if (unit.member_flags != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Array element cannot carry member flags"));
        }
        target.children[position] = std::move(unit);
        return {};
    }
    return std::unexpected(
        container_error(ErrorCategory::invalid_argument, "Unsupported array edit operation"));
}

Status apply_set(Value& target, const TypeSpec& spec, std::uint32_t operation,
                 std::uint32_t position, std::uint32_t edit_flags,
                 std::span<const uasset_typed_container_node> new_nodes, const Context& context) {
    std::vector<Value> removals;
    std::vector<Value> elements;
    split_set(target, removals, elements);
    const bool removal_list = (edit_flags & UASSET_TYPED_CONTAINER_EDIT_FLAG_REMOVAL_LIST) != 0U;
    std::vector<Value>& list = removal_list ? removals : elements;
    const std::uint32_t list_flag =
        removal_list ? static_cast<std::uint32_t>(UASSET_TYPED_CONTAINER_NODE_SET_REMOVAL) : 0U;
    if (operation == UASSET_TYPED_CONTAINER_EDIT_CLEAR) {
        if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Clear does not accept value nodes"));
        }
        removals.clear();
        elements.clear();
        join_set(target, removals, elements);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_RESIZE) {
        const Status count_status = check_resize_count(context, position);
        if (!count_status)
            return count_status;
        if (position > list.size()) {
            Value fill;
            const Status status = build_value_from_nodes(spec.children[0], new_nodes, fill);
            if (!status)
                return status;
            fill.member_flags = list_flag;
            list.resize(position, fill);
        } else if (position < list.size()) {
            if (!new_nodes.empty()) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument,
                                    "Shrinking resize does not accept fill value nodes"));
            }
            list.resize(position);
        } else if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "No-op resize does not accept value nodes"));
        }
        join_set(target, removals, elements);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_INSERT) {
        if (position > list.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Insert position is out of range"));
        }
        Value unit;
        const Status status = build_value_from_nodes(spec.children[0], new_nodes, unit);
        if (!status)
            return status;
        unit.member_flags = list_flag;
        list.insert(list.begin() + position, std::move(unit));
        join_set(target, removals, elements);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_REMOVE) {
        if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Remove does not accept value nodes"));
        }
        if (position >= list.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Remove position is out of range"));
        }
        list.erase(list.begin() + position);
        join_set(target, removals, elements);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_REPLACE) {
        if (position >= list.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Replace position is out of range"));
        }
        Value unit;
        const Status status = build_value_from_nodes(spec.children[0], new_nodes, unit);
        if (!status)
            return status;
        unit.member_flags = list_flag;
        list[position] = std::move(unit);
        join_set(target, removals, elements);
        return {};
    }
    return std::unexpected(
        container_error(ErrorCategory::invalid_argument, "Unsupported set edit operation"));
}

Status apply_map(Value& target, const TypeSpec& spec, std::uint32_t operation,
                 std::uint32_t position, std::uint32_t edit_flags,
                 std::span<const uasset_typed_container_node> new_nodes, const Context& context) {
    std::vector<Value> removals;
    std::vector<Value> pairs;
    split_map(target, removals, pairs);
    const bool removal_list = (edit_flags & UASSET_TYPED_CONTAINER_EDIT_FLAG_REMOVAL_LIST) != 0U;
    std::vector<Value>& list = removal_list ? removals : pairs;
    auto build_unit = [&](Value& unit) -> Status {
        if (removal_list) {
            const Status status = build_value_from_nodes(spec.children[0], new_nodes, unit);
            if (!status)
                return status;
            unit.member_flags = UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL;
            return {};
        }
        return build_map_pair_unit(spec, new_nodes, unit);
    };
    if (operation == UASSET_TYPED_CONTAINER_EDIT_CLEAR) {
        if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Clear does not accept value nodes"));
        }
        removals.clear();
        pairs.clear();
        target.flags &= ~static_cast<std::uint32_t>(UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL);
        join_map(target, removals, pairs);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_RESIZE) {
        const Status count_status = check_resize_count(context, position);
        if (!count_status)
            return count_status;
        if (position > list.size()) {
            Value fill;
            const Status status = build_unit(fill);
            if (!status)
                return status;
            list.resize(position, fill);
        } else if (position < list.size()) {
            if (!new_nodes.empty()) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument,
                                    "Shrinking resize does not accept fill value nodes"));
            }
            list.resize(position);
        } else if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "No-op resize does not accept value nodes"));
        }
        join_map(target, removals, pairs);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_INSERT) {
        if (position > list.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Insert position is out of range"));
        }
        Value unit;
        const Status status = build_unit(unit);
        if (!status)
            return status;
        list.insert(list.begin() + position, std::move(unit));
        join_map(target, removals, pairs);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_REMOVE) {
        if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Remove does not accept value nodes"));
        }
        if (position >= list.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Remove position is out of range"));
        }
        list.erase(list.begin() + position);
        join_map(target, removals, pairs);
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_REPLACE) {
        if (position >= list.size()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Replace position is out of range"));
        }
        Value unit;
        const Status status = build_unit(unit);
        if (!status)
            return status;
        list[position] = std::move(unit);
        join_map(target, removals, pairs);
        return {};
    }
    return std::unexpected(
        container_error(ErrorCategory::invalid_argument, "Unsupported map edit operation"));
}

Status apply_optional(Value& target, const TypeSpec& spec, std::uint32_t operation,
                      std::uint32_t edit_flags,
                      std::span<const uasset_typed_container_node> new_nodes) {
    if (edit_flags != 0U) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Optional edits cannot use a list flag"));
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_SET) {
        Value unit;
        const Status status = build_value_from_nodes(spec.children[0], new_nodes, unit);
        if (!status)
            return status;
        if (unit.member_flags != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Optional value cannot carry member flags"));
        }
        target.children.clear();
        target.children.push_back(std::move(unit));
        target.flags = 0U;
        return {};
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET) {
        if (!new_nodes.empty()) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Optional unset does not accept value nodes"));
        }
        target.children.clear();
        target.flags = 0U;
        return {};
    }
    return std::unexpected(
        container_error(ErrorCategory::invalid_argument, "Unsupported optional edit operation"));
}

} // namespace

Status apply_edit_operation(const TypeSpec& type, Value& root, std::uint32_t operation,
                            std::uint32_t target_node_index, std::uint32_t position,
                            std::uint32_t edit_flags,
                            std::span<const uasset_typed_container_node> new_nodes,
                            const Context& context) {
    if ((edit_flags & ~GAllowedEditFlags) != 0U) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unknown container edit flag"));
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_REPLACE_ROOT) {
        if (target_node_index != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Root replacement must target node zero"));
        }
        Value replacement;
        const Status status = build_value_from_nodes(type, new_nodes, replacement);
        if (!status)
            return status;
        if (replacement.member_flags != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Root replacement cannot carry member flags"));
        }
        root = std::move(replacement);
        return {};
    }
    if (operation < UASSET_TYPED_CONTAINER_EDIT_INSERT ||
        operation > UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unknown container edit operation"));
    }
    Value* target = nullptr;
    const TypeSpec* target_spec = nullptr;
    std::uint32_t next = 0U;
    if (!locate(root, &type, target_node_index, next, target, target_spec) || target == nullptr ||
        target_spec == nullptr || !is_container(target_spec->kind)) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Container edit target node is out of range"));
    }
    if ((target_spec->flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) != 0U) {
        return std::unexpected(
            container_error(ErrorCategory::unsupported_operation,
                            "Structural edits of override-mode container records are unsupported"));
    }
    if (target_spec->kind == UASSET_TYPED_CONTAINER_OPTIONAL) {
        return apply_optional(*target, *target_spec, operation, edit_flags, new_nodes);
    }
    if (operation == UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_SET ||
        operation == UASSET_TYPED_CONTAINER_EDIT_OPTIONAL_UNSET) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Optional operations require an optional target"));
    }
    switch (target_spec->kind) {
    case UASSET_TYPED_CONTAINER_ARRAY:
        return apply_array(*target, *target_spec, operation, position, edit_flags, new_nodes,
                           context);
    case UASSET_TYPED_CONTAINER_SET:
        return apply_set(*target, *target_spec, operation, position, edit_flags, new_nodes,
                         context);
    case UASSET_TYPED_CONTAINER_MAP:
        return apply_map(*target, *target_spec, operation, position, edit_flags, new_nodes,
                         context);
    default:
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Unsupported edit target container kind"));
    }
}

} // namespace libuasset::container_detail
