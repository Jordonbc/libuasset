#pragma once

#include <span>
#include <vector>

#include <libuasset/libuasset_containers.h>

#include "properties.h"

namespace libuasset {

/** The outer tag value limit, in bytes; independent of the source package size. */
inline constexpr std::size_t GMaxNumericContainerValueBytes = 8U << 20;

/**
 * Parses standard bare container values after validating the entire schema.
 * Returns stable, property-relative depth-first nodes or an error, never an
 * incomplete result. Callers decide whether the enclosing tag permits the
 * standard wire form before passing it here.
 */
ValueResult<std::vector<lu_container_node_info>>
read_numeric_container_layout(const TypeNameNode& schema,
                              std::span<const std::uint8_t> value, bool byte_swapped);

} // namespace libuasset
