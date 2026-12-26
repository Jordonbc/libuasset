#pragma once

#include <memory>
#include <libuasset/advanced/package/name_types.h>
#include <span>
#include <vector>

#include <libuasset/advanced/property/container_write.h>

#include "format/binary_types.h"

namespace libuasset::c_api_detail {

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
    std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> data{nullptr, uasset_buffer_release};
    std::size_t size = 0U;

    std::span<const std::uint8_t> value() const noexcept {
        return {data.get(), size};
    }
};

/**
 * Prepares a checked modern Array/Optional typed field without emitting a
 * containing property tag, mutating the package, or creating new names.
 * Structural and numeric type refs must resolve exactly to their supplied
 * schema step, including in an empty array or unset optional. Both spans are
 * caller-owned for the call only. The encoded output owns its complete value.
 * The parent accounts for the consumed budgets before appending any bytes.
 * Output remains unchanged on failure; error may be null.
 */
uasset_status prepare_modern_container_field(const uasset_package& package,
                                         std::span<const uasset_container_write_schema_step> schema,
                                         std::span<const uasset_name_ref> type_names,
                                         std::span<const uasset_container_write_node> nodes,
                                         ModernContainerChildBudget remaining,
                                         ModernContainerFieldWire& out, uasset_error* error);

} // namespace libuasset::c_api_detail
