// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <vector>

#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_format.h"
#include "blueprint/blueprint_node_native.h"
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

/** One resolved pin endpoint within a decoded network pin. */
struct NetworkLink {
    bool is_null = false;
    bool ambiguous = false;
    std::int32_t owning_node = 0;
    Guid pin_id{};
    bool resolved = false;
    std::uint32_t node_index = UINT32_MAX;
    std::uint32_t pin_index = UINT32_MAX;
};

/** One decoded pin entry with precomputed endpoint resolution. */
struct NetworkPin {
    bool is_null = false;
    DecodedBlueprintPin pin;
    std::vector<NetworkLink> links;
    std::vector<NetworkLink> sub_pin_links;
    NetworkLink parent_link;
    NetworkLink reference_pass_through_link;
};

/** One decoded node entry in a semantic graph network. */
struct NetworkNode {
    NodeState state = NodeState::decoded;
    std::uint32_t export_index = 0U;
    bool has_node_guid = false;
    Guid node_guid{};
    blueprint_native::ClassResolution classification;
    std::vector<NetworkPin> pins;
};

/** Reflected UEdGraph fields exposed alongside the semantic network. */
struct GraphReflected {
    /** True when a decoded Schema object reference was present. */
    bool has_schema = false;
    /** Stored Schema package index. */
    std::int32_t schema_ref = 0;
    /** True when a decoded bEditable bool was present. */
    bool has_editable = false;
    bool editable = false;
    /** True when a decoded bAllowDeletion bool was present. */
    bool has_allow_deletion = false;
    bool allow_deletion = false;
    /** True when a decoded bAllowRenaming bool was present. */
    bool has_allow_renaming = false;
    bool allow_renaming = false;
    /** True when a decoded GraphGuid struct was present. */
    bool has_graph_guid = false;
    Guid graph_guid{};
    /** True when a decoded InterfaceGuid struct was present. */
    bool has_interface_guid = false;
    Guid interface_guid{};
    /** True when a decoded SubGraphs ObjectProperty reference array was present. */
    bool has_subgraphs_property = false;
    /** Raw SubGraphs package references in wire order. */
    std::vector<std::int32_t> subgraph_refs;
    /** Raw Nodes package references in wire order (entries matched to nodes). */
    std::vector<std::int32_t> node_refs;
};

/** Complete semantic graph network snapshot. */
struct Network {
    GraphState state = GraphState::empty;
    std::uint32_t graph_export_index = 0U;
    bool has_nodes_property = false;
    std::vector<NetworkNode> nodes;
    /**
     * Count of non-null LinkedTo, SubPins, ParentPin and
     * ReferencePassThroughConnection endpoints that did not resolve uniquely
     * (unresolved or ambiguous duplicate identity).
     */
    std::uint32_t unresolved_link_count = 0U;
    /** Reflected UEdGraph fields. */
    GraphReflected graph;
};

/**
 * Decodes a UEdGraph-family export into a semantic node/pin/link network.
 *
 * The root export must classify as the proven/documented UEdGraph family
 * (exact or derived); node-shaped or other classes return
 * unsupported_operation. Each Nodes reference is decoded as a proven/documented
 * UEdGraphNode family export. Per-node content problems become node states,
 * while operational failures propagate unchanged.
 */
ValueResult<Network> decode_network(const Package& package, std::uint32_t export_index,
                                    const BlueprintFormat& format);

} // namespace libuasset::blueprint_semantic
