#pragma once

#include <cstdint>
#include <span>

#include "property/property_container_layout.h"
#include "property/typed_property_access.h"

namespace libuasset {

/** Selects fixed leaves or the wider string-container leaf set. */
enum class ContainerLeafMode { fixed, string };

/** Parsed and validated value, with a span borrowed from the loaded export. */
struct ContainerField {
    std::span<const std::uint8_t> payload;
    std::size_t offset;
    ContainerLayout layout;
};

/** Private leaf replacement; the adapter converts the public union at the C boundary. */
enum class ContainerLeafKind : std::uint8_t { numeric, boolean, name, invalid };

struct ContainerLeafValue {
    ContainerLeafKind kind = ContainerLeafKind::invalid;
    uasset_numeric_value numeric{};
    std::uint8_t boolean = 0U;
    NameRef name{};
};

/** Selects one exactly framed standard modern container and checks its entire value. */
ValueResult<ContainerField> find_tagged_container(const Package& package, PropertyStreamRange range,
                                                  std::uint32_t ordinal, ContainerLeafMode mode);

/** Returns one validated leaf span, or empty for an invalid/nonrepresentable range. */
std::span<const std::uint8_t>
container_leaf_wire(const ContainerField& field,
                    const uasset_fixed_container_node_info& node) noexcept;

/** Commits a same-width edit, using the current export's preserved script offsets. */
Status commit_container_leaf(Package& package, const PropertyStreamRange& range,
                             const ContainerField& field,
                             const uasset_fixed_container_node_info& node,
                             std::span<const std::uint8_t> encoded);

/** Validates and encodes one fixed-width leaf replacement, then commits it. */
Status replace_fixed_container_leaf(Package& package, const PropertyStreamRange& range,
                                    std::uint32_t ordinal, std::uint32_t node_index,
                                    const ContainerLeafValue& replacement, ContainerLeafMode mode);

} // namespace libuasset
