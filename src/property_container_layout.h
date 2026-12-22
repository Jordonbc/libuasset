#pragma once

#include <span>
#include <vector>

#include <libuasset/libuasset_string_containers.h>

#include "properties.h"

namespace libuasset {

struct Package;

/** The outer tag value limit, in bytes; independent of the source package size. */
inline constexpr std::size_t GMaxNumericContainerValueBytes = 8U << 20;

/** Validated bounds and encoding of a variable-width leaf, in node order. */
struct ContainerStringSlot {
    std::uint32_t node_index = 0U;
    std::uint32_t form = LU_FSTRING_EMPTY;
    std::uint64_t units = 0U;
};

/** Shared owned metadata; the encoded values are never borrowed beyond the caller. */
struct ContainerLayout {
    std::vector<lu_fixed_container_node_info> nodes;
    std::vector<ContainerStringSlot> strings;
    std::uint64_t string_wire_bytes = 0U;
};

/**
 * Parses standard bare container values after validating the entire schema.
 * Returns property-relative depth-first nodes or an error, never an incomplete
 * result. A non-NULL package enables fixed named/boolean leaves and supplies
 * their name table. Only the separate string ABI opts into variable FString.
 */
ValueResult<ContainerLayout>
read_container_layout(const TypeNameNode& schema, std::span<const std::uint8_t> value,
                      bool byte_swapped, const Package* fixed_package, bool allow_strings = false);

} // namespace libuasset
