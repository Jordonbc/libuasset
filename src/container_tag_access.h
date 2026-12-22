#pragma once

#include <span>

#include "c_api_internal.h"
#include "property_container_layout.h"

namespace libuasset::c_api_detail {

/** Preserves the narrower older ABIs while sharing one tagged value parser. */
enum class ContainerLeafMode { numeric, fixed, string };

/** Parsed and validated value, with a span borrowed from the loaded export. */
struct ContainerField {
    std::span<const std::uint8_t> payload;
    std::size_t offset;
    ContainerLayout layout;
};

/** Selects one exactly framed standard modern container and checks its entire value. */
ValueResult<ContainerField> find_tagged_container(const Package& package,
                                                  const lu_tagged_stream_range& range,
                                                  std::uint32_t ordinal,
                                                  ContainerLeafMode mode);

/** Returns one validated leaf span, or empty for an invalid/nonrepresentable range. */
std::span<const std::uint8_t>
container_leaf_wire(const ContainerField& field, const lu_fixed_container_node_info& node) noexcept;

/** Commits a same-width edit, using the current export's preserved script offsets. */
lu_status commit_container_leaf(Package& package, const lu_tagged_stream_range& range,
                                const ContainerField& field,
                                const lu_fixed_container_node_info& node,
                                std::span<const std::uint8_t> encoded, lu_error* error);

/** Shared typed fixed-leaf operation for all three public snapshot ABIs. */
lu_status set_fixed_container_leaf(lu_package* package, const lu_tagged_stream_range* range,
                                   std::uint32_t ordinal, std::uint32_t node_index,
                                   const lu_fixed_container_leaf* replacement, lu_error* error,
                                   ContainerLeafMode mode);

} // namespace libuasset::c_api_detail
