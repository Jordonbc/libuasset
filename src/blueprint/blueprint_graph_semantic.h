// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <vector>

#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_format.h"
#include "core/error.h"
#include "package/package.h"

namespace libuasset::blueprint_semantic {

/** Per-node decode state in a semantic graph network. */
enum class NodeState : std::uint32_t {
    decoded = 0U,
    pins_unavailable = 1U,
    unsupported_class = 2U,
    malformed = 3U
};

/** Overall graph Nodes classification; unsupported roots return an error. */
enum class GraphState : std::uint32_t { nodes = 0U, empty = 1U };

/** One resolved LinkedTo endpoint within a decoded network pin. */
struct NetworkLink {
    bool is_null = false;
    std::int32_t owning_node = 0;
    Guid pin_id{};
    bool resolved = false;
    std::uint32_t node_index = UINT32_MAX;
    std::uint32_t pin_index = UINT32_MAX;
};

/** One decoded pin entry with precomputed link resolution. */
struct NetworkPin {
    bool is_null = false;
    DecodedBlueprintPin pin;
    std::vector<NetworkLink> links;
};

/** One decoded node entry in a semantic graph network. */
struct NetworkNode {
    NodeState state = NodeState::decoded;
    std::uint32_t export_index = 0U;
    bool has_node_guid = false;
    Guid node_guid{};
    std::vector<NetworkPin> pins;
};

/** Complete semantic graph network snapshot. */
struct Network {
    GraphState state = GraphState::empty;
    std::uint32_t graph_export_index = 0U;
    bool has_nodes_property = false;
    std::vector<NetworkNode> nodes;
    std::uint32_t unresolved_link_count = 0U;
};

/**
 * Decodes a UEdGraph export into a semantic node/pin/link network.
 *
 * The root export must be an exact UEdGraph; node-shaped or other classes
 * return unsupported_operation. Each Nodes reference is decoded as an exact
 * UEdGraphNode export. Per-node content problems become node states, while
 * operational failures propagate unchanged.
 */
ValueResult<Network> decode_network(const Package& package, std::uint32_t export_index,
                                    const BlueprintFormat& format);

} // namespace libuasset::blueprint_semantic
