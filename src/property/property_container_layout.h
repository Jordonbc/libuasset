// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <span>
#include <vector>

#include "core/numeric_types.h"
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
/** Sentinel for an absent parent, child or sibling node. */
inline constexpr std::uint32_t GContainerNoIndex = UINT32_MAX;

/** Private node kinds mirroring the fixed and string container ABI vocabulary. */
enum class ContainerNodeKind : std::uint32_t {
    numeric = 1U,
    array = 2U,
    set = 3U,
    map = 4U,
    optional = 5U,
    map_pair = 6U,
    boolean = 7U,
    name = 8U,
    fstring = 9U,
};

/** Private serialized role of a node in its parent. */
enum class ContainerNodeRole : std::uint32_t {
    root = 0U,
    array_element = 1U,
    set_removal = 2U,
    set_element = 3U,
    map_removal = 4U,
    map_entry = 5U,
    map_key = 6U,
    map_value = 7U,
    optional_value = 8U,
};

/** Private container node presence, replacement and editability flags. */
enum class ContainerNodeFlag : std::uint32_t {
    none = 0U,
    optional_present = 1U << 0,
    map_replaces_defaults = 1U << 1,
    leaf_editable = 1U << 2,
};

/** Private string wire form identifiers aligned with the public FString form. */
enum class ContainerStringForm : std::uint32_t { empty = 0U, ansi = 1U, utf16 = 2U };

/** Validated bounds and encoding of a variable-width leaf, in node order. */
struct ContainerStringSlot {
    std::uint32_t node_index = 0U;
    ContainerStringForm form = ContainerStringForm::empty;
    std::uint64_t units = 0U;
};

/** Private typed fixed-width container leaf. */
struct ContainerLeaf {
    ContainerNodeKind kind = ContainerNodeKind::numeric;
    NumericValue numeric{};
    std::uint8_t boolean = 0U;
    NameRef name{};
};

/** Private depth-first container node metadata and typed leaf. */
struct ContainerNode {
    ContainerNodeKind kind = ContainerNodeKind::numeric;
    ContainerNodeRole role = ContainerNodeRole::root;
    std::uint32_t flags = 0U;
    std::uint32_t parent_index = GContainerNoIndex;
    std::uint32_t first_child = GContainerNoIndex;
    std::uint32_t next_sibling = GContainerNoIndex;
    std::uint32_t child_count = 0U;
    std::uint64_t value_offset = 0U;
    std::uint64_t value_size = 0U;
    ContainerLeaf leaf;
};

/** Shared owned metadata; the encoded values are never borrowed beyond the caller. */
struct ContainerLayout {
    std::vector<ContainerNode> nodes;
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
