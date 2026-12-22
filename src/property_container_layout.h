#pragma once

#include <span>
#include <vector>

#include <libuasset/libuasset_fixed_containers.h>

#include "properties.h"

namespace libuasset {

struct Package;

/** The outer tag value limit, in bytes; independent of the source package size. */
inline constexpr std::size_t GMaxNumericContainerValueBytes = 8U << 20;

/**
 * Parses standard bare container values after validating the entire schema.
 * Returns stable, property-relative depth-first nodes or an error, never an
 * incomplete result. Callers decide whether the enclosing tag permits the
 * standard wire form before passing it here. A non-NULL package enables named
 * and boolean leaves and supplies the name table; NULL retains numeric-only
 * behavior for the original API.
 */
ValueResult<std::vector<lu_fixed_container_node_info>>
read_container_layout(const TypeNameNode& schema, std::span<const std::uint8_t> value,
                      bool byte_swapped, const Package* fixed_package);

} // namespace libuasset
