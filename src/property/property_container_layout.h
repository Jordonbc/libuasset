#pragma once

#include <span>
#include <vector>

#include <libuasset/advanced/property/string_containers.h>

#include "core/parse_limits.h"
#include "property/properties.h"

namespace libuasset {

struct Package;

/** The outer tag value limit, in bytes; independent of the source package size. */
inline constexpr std::size_t GMaxNumericContainerValueBytes = 8U << 20;
/** Shared parser/authoring caps for standard recursive container values. */
inline constexpr std::size_t GContainerMaxDepth = 32U;
inline constexpr std::size_t GContainerMaxNodes = 1U << 16;
inline constexpr std::size_t GContainerMaxStrings = 8192U;
inline constexpr std::uint64_t GContainerMaxStringWire = 4U << 20;

/** Validated bounds and encoding of a variable-width leaf, in node order. */
struct ContainerStringSlot {
    std::uint32_t node_index = 0U;
    std::uint32_t form = UASSET_FSTRING_EMPTY;
    std::uint64_t units = 0U;
};

/** Shared owned metadata; the encoded values are never borrowed beyond the caller. */
struct ContainerLayout {
    std::vector<uasset_fixed_container_node_info> nodes;
    std::vector<ContainerStringSlot> strings;
    std::uint64_t string_wire_bytes = 0U;
};

/**
 * Parses standard bare container values after validating the entire schema.
 * Returns property-relative depth-first nodes or an error, never an incomplete
 * result. A non-NULL package enables fixed named/boolean leaves and supplies
 * their name table. Only the separate string ABI opts into variable FString.
 */
ValueResult<ContainerLayout> read_container_layout(const TypeNameNode& schema,
                                                   std::span<const std::uint8_t> value,
                                                   bool byte_swapped, const Package* fixed_package,
                                                   bool allow_strings = false,
                                                   const ParseLimits* limits_override = nullptr);

} // namespace libuasset
