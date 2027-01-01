// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_graph_semantic.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_format_resolve.h"
#include "api/advanced/blueprint/c_api_blueprint_pin_adapter.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_graph_semantic.h"

/** Owned semantic graph network snapshot. */
struct uasset_blueprint_graph_network {
    /** Decoded Private semantic model. */
    libuasset::blueprint_semantic::Network data;
};

namespace {

using libuasset::blueprint_semantic::GraphState;
using libuasset::blueprint_semantic::Network;
using libuasset::blueprint_semantic::NetworkLink;
using libuasset::blueprint_semantic::NetworkNode;
using libuasset::blueprint_semantic::NetworkPin;
using libuasset::blueprint_semantic::NodeState;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::store_guid_bytes;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_strings;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint";

static_assert(static_cast<std::uint32_t>(NodeState::decoded) == UASSET_BLUEPRINT_NODE_DECODED,
              "Semantic node state parity: decoded");
static_assert(static_cast<std::uint32_t>(NodeState::pins_unavailable) ==
                  UASSET_BLUEPRINT_NODE_PINS_UNAVAILABLE,
              "Semantic node state parity: pins_unavailable");
static_assert(static_cast<std::uint32_t>(NodeState::unsupported_class) ==
                  UASSET_BLUEPRINT_NODE_UNSUPPORTED_CLASS,
              "Semantic node state parity: unsupported_class");
static_assert(static_cast<std::uint32_t>(NodeState::malformed) == UASSET_BLUEPRINT_NODE_MALFORMED,
              "Semantic node state parity: malformed");
static_assert(static_cast<std::uint32_t>(GraphState::nodes) ==
                  UASSET_BLUEPRINT_GRAPH_SEMANTIC_NODES,
              "Semantic graph state parity: nodes");
static_assert(static_cast<std::uint32_t>(GraphState::empty) ==
                  UASSET_BLUEPRINT_GRAPH_SEMANTIC_EMPTY,
              "Semantic graph state parity: empty");

/** Fills one public link info from an internal resolved endpoint. */
void fill_link_info(const NetworkLink& link, uasset_blueprint_graph_link_info& info) {
    info = {};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.node_index = UINT32_MAX;
    info.pin_index = UINT32_MAX;
    if (link.is_null) {
        info.is_null = 1U;
        return;
    }
    info.owning_node = link.owning_node;
    store_guid_bytes(link.pin_id, info.pin_id);
    if (link.resolved) {
        info.resolved = 1U;
        info.node_index = link.node_index;
        info.pin_index = link.pin_index;
    } else if (link.ambiguous) {
        info.ambiguous = 1U;
    }
}

} // namespace

uasset_status uasset_blueprint_decode_graph_network(uasset_package* package, uint32_t export_index,
                                                    const uasset_blueprint_format* format_or_null,
                                                    uasset_blueprint_graph_network** out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            uasset_blueprint_format resolved{};
            const uasset_status format_status =
                libuasset::c_api_blueprint_detail::resolve_public_blueprint_format(
                    *package, format_or_null, resolved, error);
            if (format_status != UASSET_OK) {
                return format_status;
            }
            const libuasset::ValueResult<libuasset::BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(resolved);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            libuasset::ValueResult<Network> decoded = libuasset::blueprint_semantic::decode_network(
                package->package, export_index, *parsed_format);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_blueprint_graph_network> network =
                std::make_unique<uasset_blueprint_graph_network>();
            network->data = std::move(*decoded);
            *out = network.release();
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network decode failure");
}

uasset_status uasset_blueprint_graph_network_get_info(const uasset_blueprint_graph_network* network,
                                                      uasset_blueprint_graph_network_info* out,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network and output are required");
            }
            const Network& data = network->data;
            uasset_blueprint_graph_network_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.state = static_cast<std::uint32_t>(data.state);
            info.graph_export_index = data.graph_export_index;
            info.has_nodes_property = data.has_nodes_property ? 1U : 0U;
            info.unresolved_link_count = data.unresolved_link_count;
            info.node_count = static_cast<std::uint32_t>(data.nodes.size());
            for (const NetworkNode& node : data.nodes) {
                switch (node.state) {
                case NodeState::decoded:
                    ++info.decoded_node_count;
                    break;
                case NodeState::pins_unavailable:
                    ++info.pins_unavailable_node_count;
                    break;
                case NodeState::unsupported_class:
                    ++info.unsupported_node_count;
                    break;
                default:
                    ++info.malformed_node_count;
                    break;
                }
                info.pin_count += static_cast<std::uint32_t>(node.pins.size());
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network info failure");
}

uasset_status uasset_blueprint_graph_network_get_node(const uasset_blueprint_graph_network* network,
                                                      uint32_t node_index,
                                                      uasset_blueprint_graph_node_info* out,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr ||
                static_cast<std::size_t>(node_index) >= network->data.nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node index or output is invalid");
            }
            const NetworkNode& node = network->data.nodes[node_index];
            uasset_blueprint_graph_node_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.state = static_cast<std::uint32_t>(node.state);
            info.export_index = node.export_index;
            info.pin_count = static_cast<std::uint32_t>(node.pins.size());
            info.has_node_guid = node.has_node_guid ? 1U : 0U;
            if (node.has_node_guid) {
                store_guid_bytes(node.node_guid, info.node_guid);
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network node failure");
}

uasset_status uasset_blueprint_graph_network_get_pin(const uasset_blueprint_graph_network* network,
                                                     uint32_t node_index, uint32_t pin_index,
                                                     uasset_blueprint_graph_pin_info* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr ||
                static_cast<std::size_t>(node_index) >= network->data.nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node index or output is invalid");
            }
            const NetworkNode& node = network->data.nodes[node_index];
            if (static_cast<std::size_t>(pin_index) >= node.pins.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, pin index or output is invalid");
            }
            const NetworkPin& entry = node.pins[pin_index];
            uasset_blueprint_graph_pin_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.is_null = entry.is_null ? 1U : 0U;
            if (!entry.is_null) {
                const libuasset::DecodedBlueprintPin& p = entry.pin;
                info.pin_name_is_fname = p.pin_name_is_fname ? 1U : 0U;
                info.has_friendly_name = p.friendly_name.present ? 1U : 0U;
                info.has_source_index = p.has_source_index ? 1U : 0U;
                info.has_default_object = p.has_default_object ? 1U : 0U;
                info.has_persistent_guid = p.has_persistent_guid ? 1U : 0U;
                info.has_flags = p.has_flags ? 1U : 0U;
                info.direction = p.direction;
                info.owning_node = p.owning_node;
                store_guid_bytes(p.pin_id, info.pin_id);
                info.container_type = p.pin_type.container_type;
                info.pin_is_reference = p.pin_type.is_reference ? 1U : 0U;
                info.source_index = p.source_index;
                info.pin_sub_category_object = p.pin_type.pin_sub_category_object;
                info.default_object = p.default_object;
                info.linked_to_count = static_cast<std::uint32_t>(p.linked_to.entries.size());
                if (p.has_persistent_guid) {
                    store_guid_bytes(p.persistent_guid, info.persistent_guid);
                }
                info.flags = p.flags;
                const std::string& default_value = p.default_value;
                const std::string& auto_default = p.autogenerated_default_value;
                const libuasset::DecodedBlueprintPinType& type = p.pin_type;
                const uasset_status strings_status = make_uasset_strings(
                    {{&p.pin_name, &info.pin_name},
                     {&p.pin_tool_tip, &info.pin_tool_tip},
                     {&type.pin_category, &info.pin_category},
                     {&type.pin_category_normalized, &info.pin_category_normalized},
                     {&type.pin_sub_category, &info.pin_sub_category},
                     {&default_value, &info.default_value},
                     {&auto_default, &info.autogenerated_default_value}},
                    error);
                if (strings_status != UASSET_OK) {
                    return strings_status;
                }
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network pin failure");
}

void uasset_blueprint_graph_pin_info_release(uasset_blueprint_graph_pin_info* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->pin_name);
    uasset_string_release(&value->pin_tool_tip);
    uasset_string_release(&value->pin_category);
    uasset_string_release(&value->pin_category_normalized);
    uasset_string_release(&value->pin_sub_category);
    uasset_string_release(&value->default_value);
    uasset_string_release(&value->autogenerated_default_value);
    std::memset(value, 0, sizeof(*value));
}

uasset_status uasset_blueprint_graph_network_get_pin_link(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uint32_t link_index, uasset_blueprint_graph_link_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr ||
                static_cast<std::size_t>(node_index) >= network->data.nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node index or output is invalid");
            }
            const NetworkNode& node = network->data.nodes[node_index];
            if (static_cast<std::size_t>(pin_index) >= node.pins.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, pin index or output is invalid");
            }
            const NetworkPin& pin = node.pins[pin_index];
            if (static_cast<std::size_t>(link_index) >= pin.links.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Link index is out of range");
            }
            const NetworkLink& link = pin.links[link_index];
            uasset_blueprint_graph_link_info info{};
            fill_link_info(link, info);
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network pin link failure");
}

uasset_status
uasset_blueprint_graph_network_get_pin_detail(const uasset_blueprint_graph_network* network,
                                              uint32_t node_index, uint32_t pin_index,
                                              uasset_blueprint_pin* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr ||
                static_cast<std::size_t>(node_index) >= network->data.nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node index or output is invalid");
            }
            const NetworkNode& node = network->data.nodes[node_index];
            if (static_cast<std::size_t>(pin_index) >= node.pins.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Pin index is out of range");
            }
            const NetworkPin& entry = node.pins[pin_index];
            uasset_blueprint_pin result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            if (entry.is_null) {
                result.is_null = 1U;
                *out = result;
                return UASSET_OK;
            }
            const uasset_status filled =
                libuasset::c_api_blueprint_detail::fill_pin(entry.pin, result, error);
            if (filled != UASSET_OK) {
                return filled;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network pin detail failure");
}

uasset_status uasset_blueprint_graph_network_get_pin_sub_link(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uint32_t link_index, uasset_blueprint_graph_link_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr ||
                static_cast<std::size_t>(node_index) >= network->data.nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node index or output is invalid");
            }
            const NetworkNode& node = network->data.nodes[node_index];
            if (static_cast<std::size_t>(pin_index) >= node.pins.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Pin index is out of range");
            }
            const NetworkPin& pin = node.pins[pin_index];
            if (static_cast<std::size_t>(link_index) >= pin.sub_pin_links.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "SubPins index is out of range");
            }
            uasset_blueprint_graph_link_info info{};
            fill_link_info(pin.sub_pin_links[link_index], info);
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network SubPins link failure");
}

uasset_status uasset_blueprint_graph_network_get_pin_parent_link(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uasset_blueprint_graph_link_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr ||
                static_cast<std::size_t>(node_index) >= network->data.nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node index or output is invalid");
            }
            const NetworkNode& node = network->data.nodes[node_index];
            if (static_cast<std::size_t>(pin_index) >= node.pins.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Pin index is out of range");
            }
            uasset_blueprint_graph_link_info info{};
            fill_link_info(node.pins[pin_index].parent_link, info);
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network ParentPin link failure");
}

uasset_status uasset_blueprint_graph_network_get_pin_reference_pass_through_link(
    const uasset_blueprint_graph_network* network, uint32_t node_index, uint32_t pin_index,
    uasset_blueprint_graph_link_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr ||
                static_cast<std::size_t>(node_index) >= network->data.nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node index or output is invalid");
            }
            const NetworkNode& node = network->data.nodes[node_index];
            if (static_cast<std::size_t>(pin_index) >= node.pins.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Pin index is out of range");
            }
            uasset_blueprint_graph_link_info info{};
            fill_link_info(node.pins[pin_index].reference_pass_through_link, info);
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network pass-through link failure");
}

uasset_status uasset_blueprint_graph_network_get_node_class(
    const uasset_blueprint_graph_network* network, uint32_t node_index,
    uasset_blueprint_graph_node_class_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr ||
                static_cast<std::size_t>(node_index) >= network->data.nodes.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node index or output is invalid");
            }
            const NetworkNode& node = network->data.nodes[node_index];
            uasset_blueprint_graph_node_class_info info{};
            const uasset_status status = libuasset::c_api_blueprint_detail::fill_class_info(
                node.classification, info, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network node class failure");
}

uasset_status
uasset_blueprint_graph_network_get_reflected_info(const uasset_blueprint_graph_network* network,
                                                  uasset_blueprint_graph_reflected_info* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network and output are required");
            }
            const libuasset::blueprint_semantic::GraphReflected& graph = network->data.graph;
            uasset_blueprint_graph_reflected_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.schema_ref = graph.schema_ref;
            info.node_ref_count = static_cast<std::uint32_t>(network->data.graph.node_refs.size());
            info.subgraph_ref_count = static_cast<std::uint32_t>(graph.subgraph_refs.size());
            info.has_schema = graph.has_schema ? 1U : 0U;
            info.has_editable = graph.has_editable ? 1U : 0U;
            info.editable = graph.editable ? 1U : 0U;
            info.has_allow_deletion = graph.has_allow_deletion ? 1U : 0U;
            info.allow_deletion = graph.allow_deletion ? 1U : 0U;
            info.has_allow_renaming = graph.has_allow_renaming ? 1U : 0U;
            info.allow_renaming = graph.allow_renaming ? 1U : 0U;
            info.has_graph_guid = graph.has_graph_guid ? 1U : 0U;
            info.has_interface_guid = graph.has_interface_guid ? 1U : 0U;
            info.has_subgraphs_property = graph.has_subgraphs_property ? 1U : 0U;
            if (graph.has_graph_guid) {
                store_guid_bytes(graph.graph_guid, info.graph_guid);
            }
            if (graph.has_interface_guid) {
                store_guid_bytes(graph.interface_guid, info.interface_guid);
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network reflected info failure");
}

uasset_status
uasset_blueprint_graph_network_get_subgraph_ref(const uasset_blueprint_graph_network* network,
                                                uint32_t index, int32_t* out_ref,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out_ref == nullptr ||
                static_cast<std::size_t>(index) >= network->data.graph.subgraph_refs.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, subgraph index or output is invalid");
            }
            *out_ref = network->data.graph.subgraph_refs[index];
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network SubGraphs reference failure");
}

uasset_status
uasset_blueprint_graph_network_get_node_ref(const uasset_blueprint_graph_network* network,
                                            uint32_t index, int32_t* out_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (network == nullptr || out_ref == nullptr ||
                static_cast<std::size_t>(index) >= network->data.graph.node_refs.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Network, node reference index or output is invalid");
            }
            *out_ref = network->data.graph.node_refs[index];
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph network Nodes reference failure");
}

void uasset_blueprint_graph_network_release(uasset_blueprint_graph_network* network) {
    delete network;
}
