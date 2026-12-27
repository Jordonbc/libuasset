// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "format/binary_types.h"
#include "property/container_value_encode.h"

namespace libuasset {

struct Package;

namespace container_detail {

/** One validated modern type node, in the prefix order used by property tags. */
struct ModernContainerTypeNode {
    NameRef name;
    std::int32_t inner_count = 0;
};

/**
 * Remaining budgets at the generic structure's child boundary. type_steps
 * includes this field's own root. wire_bytes includes the complete type-name
 * tree and the payload, but excludes the containing tag's other header bytes.
 */
struct ModernContainerChildBudget {
    std::size_t type_steps;
    std::size_t value_nodes;
    std::size_t wire_bytes;
};

/** Detached payload and associated, independently validated type-name nodes. */
struct ModernContainerFieldWire {
    std::vector<ModernContainerTypeNode> type;
    std::vector<std::uint8_t> data;

    std::span<const std::uint8_t> value() const noexcept {
        return data;
    }
};

/**
 * Prepares a checked modern Array/Optional typed field without emitting a
 * containing property tag, mutating the package, or creating new names.
 * Structural and numeric type refs must resolve exactly to their supplied
 * schema step, including in an empty array or unset optional. Both spans are
 * caller-owned for the call only. The encoded output owns its complete value.
 * The parent accounts for the consumed budgets before appending any bytes.
 */
ValueResult<ModernContainerFieldWire> prepare_modern_container_field(
    const Package& package, std::span<const UnaryContainerSchemaStep> schema,
    std::span<const NameRef> type_names, std::span<const UnaryContainerValueNode> nodes,
    ModernContainerChildBudget remaining);

} // namespace container_detail
} // namespace libuasset
