// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_graph_semantic.h"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "blueprint/blueprint_graph_common.h"
#include "blueprint/blueprint_node_native.h"
#include "blueprint/blueprint_reflected.h"
#include "blueprint/blueprint_value_node.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/object_property_frame.h"
#include "property/property_values.h"

namespace libuasset::blueprint_semantic {
namespace {

constexpr const char* GSection = "blueprint";

constexpr std::int32_t GEdGraphPinOptimizedBlueprints = 4;

/** Builds a stable 16-byte key from a GUID. */
std::string guid_key(const Guid& guid) {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    std::string key;
    key.resize(16U);
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            key[word * 4U + byte] = static_cast<char>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
    return key;
}

/** Propagates only operational errors; content failures become caller states. */
bool is_operational_error(const Error& error) {
    return error.category == ErrorCategory::internal_error;
}

/** Extracts an optional bool scalar reflected field. */
void extract_bool_field(const blueprint_reflected::ReflectedObject& object,
                        blueprint_reflected::ReflectedField field, bool& has_value,
                        bool& out_value) {
    const blueprint_reflected::ReflectedTag* tag = blueprint_reflected::find_tag(object, field);
    if (tag == nullptr || tag->state != blueprint_reflected::ReflectedTagState::decoded ||
        tag->document.nodes.empty()) {
        return;
    }
    const ValueResult<bool> value = blueprint_value::node_to_bool(tag->document, 0U);
    if (!value) {
        return;
    }
    has_value = true;
    out_value = *value;
}

/** Extracts an optional object reference scalar reflected field. */
void extract_ref_field(const blueprint_reflected::ReflectedObject& object,
                       blueprint_reflected::ReflectedField field, bool& has_value,
                       std::int32_t& out_ref) {
    const blueprint_reflected::ReflectedTag* tag = blueprint_reflected::find_tag(object, field);
    if (tag == nullptr || tag->state != blueprint_reflected::ReflectedTagState::decoded ||
        tag->document.nodes.empty()) {
        return;
    }
    const ValueResult<std::int32_t> value =
        blueprint_value::node_to_package_index(tag->document, 0U);
    if (!value) {
        return;
    }
    has_value = true;
    out_ref = *value;
}

/** Extracts an optional GUID struct reflected field. */
void extract_guid_field(const blueprint_reflected::ReflectedObject& object,
                        blueprint_reflected::ReflectedField field, bool& has_value,
                        Guid& out_guid) {
    const blueprint_reflected::ReflectedTag* tag = blueprint_reflected::find_tag(object, field);
    if (tag == nullptr || tag->state != blueprint_reflected::ReflectedTagState::decoded ||
        tag->document.nodes.empty()) {
        return;
    }
    const ValueResult<Guid> value = blueprint_value::node_to_guid(tag->document, 0U);
    if (!value) {
        return;
    }
    has_value = true;
    out_guid = *value;
}

/** Extracts an optional ObjectProperty reference array field. */
void extract_ref_array_field(const Package& package,
                             const blueprint_reflected::ReflectedObject& object,
                             blueprint_reflected::ReflectedField field, bool& has_property,
                             std::vector<std::int32_t>& out_refs) {
    const blueprint_reflected::ReflectedTag* tag = blueprint_reflected::find_tag(object, field);
    if (tag == nullptr || tag->state != blueprint_reflected::ReflectedTagState::decoded ||
        tag->document.nodes.empty() || tag->document.nodes[0].kind != GValueKindArray ||
        !blueprint_graph_common::array_type_is_object_array(package, *tag)) {
        return;
    }
    std::vector<std::int32_t> refs;
    for (const std::uint32_t child : blueprint_value::child_nodes(tag->document, 0U)) {
        const DecodedValueNode* node = blueprint_value::node_at(tag->document, child);
        if (node == nullptr || !blueprint_graph_common::is_reference_kind(node->kind)) {
            return;
        }
        const ValueResult<std::int32_t> reference =
            blueprint_value::node_to_package_index(tag->document, child);
        if (!reference) {
            return;
        }
        refs.push_back(*reference);
    }
    has_property = true;
    out_refs = std::move(refs);
}

/** Extracts reflected UEdGraph fields alongside the semantic network. */
void extract_graph_fields(const Package& package,
                          const blueprint_reflected::ReflectedObject& object, GraphReflected& out) {
    extract_ref_field(object, blueprint_reflected::ReflectedField::schema, out.has_schema,
                      out.schema_ref);
    extract_bool_field(object, blueprint_reflected::ReflectedField::b_editable, out.has_editable,
                       out.editable);
    extract_bool_field(object, blueprint_reflected::ReflectedField::b_allow_deletion,
                       out.has_allow_deletion, out.allow_deletion);
    extract_bool_field(object, blueprint_reflected::ReflectedField::b_allow_renaming,
                       out.has_allow_renaming, out.allow_renaming);
    extract_guid_field(object, blueprint_reflected::ReflectedField::graph_guid, out.has_graph_guid,
                       out.graph_guid);
    extract_guid_field(object, blueprint_reflected::ReflectedField::interface_guid,
                       out.has_interface_guid, out.interface_guid);
    extract_ref_array_field(package, object, blueprint_reflected::ReflectedField::subgraphs,
                            out.has_subgraphs_property, out.subgraph_refs);
}

/** Extracts an optional NodeGuid from a decoded reflected frame. */
Status extract_node_guid(const blueprint_reflected::ReflectedObject& object, NetworkNode& node) {
    const blueprint_reflected::ReflectedTag* tag =
        blueprint_reflected::find_tag(object, blueprint_reflected::ReflectedField::node_guid);
    if (tag == nullptr || tag->state != blueprint_reflected::ReflectedTagState::decoded ||
        tag->document.nodes.empty()) {
        return {};
    }
    const ValueResult<Guid> guid = blueprint_value::node_to_guid(tag->document, 0U);
    if (!guid) {
        if (is_operational_error(guid.error())) {
            return std::unexpected(guid.error());
        }
        return {};
    }
    node.has_node_guid = true;
    node.node_guid = *guid;
    return {};
}

/** Decodes one UEdGraphNode family export and its owning-node Pins array. */
Status decode_node(const Package& package, std::uint32_t export_index,
                   const BlueprintFormat& format, NetworkNode& out) {
    out.export_index = export_index;
    const ExportTable& exports = package.exports;
    const blueprint_native::ClassResolution classification =
        blueprint_native::classify_class(package, exports[export_index].class_index, nullptr);
    out.classification = classification;
    if (classification.error.category != ErrorCategory::none) {
        if (is_operational_error(classification.error)) {
            return std::unexpected(classification.error);
        }
        out.state = NodeState::malformed;
        return {};
    }
    if (classification.family != blueprint_native::ClassFamily::node) {
        out.state = NodeState::unsupported_class;
        return {};
    }
    const ValueResult<ObjectPropertyFrameRead> read =
        read_export_property_frame(package, export_index);
    if (!read) {
        if (is_operational_error(read.error())) {
            return std::unexpected(read.error());
        }
        out.state = NodeState::malformed;
        return {};
    }
    const blueprint_reflected::ReflectedFrame frame =
        blueprint_graph_common::reflected_frame_from(*read);
    ValueResult<blueprint_reflected::ReflectedObject> reflected =
        blueprint_reflected::parse_reflected_object(package, export_index, frame,
                                                    blueprint_reflected::object_kind::ed_graph_node,
                                                    classification.class_path);
    if (!reflected) {
        if (is_operational_error(reflected.error())) {
            return std::unexpected(reflected.error());
        }
        out.state = NodeState::malformed;
        return {};
    }
    const Status guid_status = extract_node_guid(*reflected, out);
    if (!guid_status) {
        return guid_status;
    }
    if (frame.is_class_default_object) {
        out.state = NodeState::pins_unavailable;
        return {};
    }
    if (format.blueprints_object_version < GEdGraphPinOptimizedBlueprints) {
        out.state = NodeState::pins_unavailable;
        return {};
    }
    ValueResult<blueprint_native::DecodedNodeNative> native =
        blueprint_native::decode_node_native(package, export_index, format, nullptr);
    if (!native) {
        if (is_operational_error(native.error())) {
            return std::unexpected(native.error());
        }
        out.state = native.error().category == ErrorCategory::unsupported_operation
                        ? NodeState::pins_unavailable
                        : NodeState::malformed;
        return {};
    }
    const std::int32_t expected_owner = static_cast<std::int32_t>(export_index + 1U);
    for (const DecodedBlueprintPinEntry& entry : native->pins.entries) {
        if (!entry.is_null && entry.pin.owning_node != expected_owner) {
            out.state = NodeState::malformed;
            return {};
        }
    }
    out.state = NodeState::decoded;
    out.pins.reserve(native->pins.entries.size());
    for (DecodedBlueprintPinEntry& entry : native->pins.entries) {
        NetworkPin pin;
        pin.is_null = entry.is_null;
        if (!entry.is_null) {
            pin.pin = std::move(entry.pin);
        }
        out.pins.push_back(std::move(pin));
    }
    return {};
}

/** Resolves recorded pin links against the deduplicated network identity map. */
void resolve_links(Network& network) {
    struct Location {
        std::uint32_t node_index = 0U;
        std::uint32_t pin_index = 0U;
        bool ambiguous = false;
    };
    std::map<std::pair<std::int32_t, std::string>, Location> index;
    for (std::uint32_t node_index = 0U; node_index < network.nodes.size(); ++node_index) {
        const NetworkNode& node = network.nodes[node_index];
        for (std::uint32_t pin_index = 0U; pin_index < node.pins.size(); ++pin_index) {
            const NetworkPin& pin = node.pins[pin_index];
            if (pin.is_null) {
                continue;
            }
            const std::int32_t owner = static_cast<std::int32_t>(node.export_index + 1U);
            const std::pair<std::int32_t, std::string> key =
                std::make_pair(owner, guid_key(pin.pin.pin_id));
            const std::map<std::pair<std::int32_t, std::string>, Location>::iterator found =
                index.find(key);
            if (found == index.end()) {
                index.emplace(key, Location{node_index, pin_index, false});
            } else {
                found->second.ambiguous = true;
            }
        }
    }
    const auto resolve_one = [&index](const DecodedBlueprintPinRef& ref, NetworkLink& link) {
        if (ref.kind == BlueprintPinRefKind::null_reference) {
            link.is_null = true;
            return;
        }
        link.owning_node = ref.owning_node;
        link.pin_id = ref.pin_id;
        const std::map<std::pair<std::int32_t, std::string>, Location>::iterator found =
            index.find(std::make_pair(ref.owning_node, guid_key(ref.pin_id)));
        if (found == index.end()) {
            return;
        }
        if (found->second.ambiguous) {
            link.ambiguous = true;
            return;
        }
        link.resolved = true;
        link.node_index = found->second.node_index;
        link.pin_index = found->second.pin_index;
    };
    for (NetworkNode& node : network.nodes) {
        for (NetworkPin& pin : node.pins) {
            if (pin.is_null) {
                continue;
            }
            pin.links.reserve(pin.pin.linked_to.entries.size());
            for (const DecodedBlueprintPinRef& ref : pin.pin.linked_to.entries) {
                NetworkLink link;
                resolve_one(ref, link);
                if (!link.is_null && !link.resolved) {
                    ++network.unresolved_link_count;
                }
                pin.links.push_back(link);
            }
            pin.sub_pin_links.reserve(pin.pin.sub_pins.entries.size());
            for (const DecodedBlueprintPinRef& ref : pin.pin.sub_pins.entries) {
                NetworkLink link;
                resolve_one(ref, link);
                if (!link.is_null && !link.resolved) {
                    ++network.unresolved_link_count;
                }
                pin.sub_pin_links.push_back(link);
            }
            resolve_one(pin.pin.parent_pin, pin.parent_link);
            if (!pin.parent_link.is_null && !pin.parent_link.resolved) {
                ++network.unresolved_link_count;
            }
            resolve_one(pin.pin.reference_pass_through, pin.reference_pass_through_link);
            if (!pin.reference_pass_through_link.is_null &&
                !pin.reference_pass_through_link.resolved) {
                ++network.unresolved_link_count;
            }
        }
    }
}

} // namespace

ValueResult<Network> decode_network(const Package& package, std::uint32_t export_index,
                                    const BlueprintFormat& format) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports[export_index];
    const blueprint_native::ClassResolution root_classification =
        blueprint_native::classify_class(package, entry.class_index, nullptr);
    if (root_classification.error.category != ErrorCategory::none) {
        return std::unexpected(root_classification.error);
    }
    if (root_classification.family != blueprint_native::ClassFamily::graph) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Graph network root export is not a proven UEdGraph family", GSection));
    }
    const ValueResult<ObjectPropertyFrameRead> read =
        read_export_property_frame(package, export_index);
    if (!read) {
        return std::unexpected(read.error());
    }
    const blueprint_reflected::ReflectedFrame frame =
        blueprint_graph_common::reflected_frame_from(*read);
    ValueResult<blueprint_reflected::ReflectedObject> reflected =
        blueprint_reflected::parse_reflected_object(package, export_index, frame,
                                                    blueprint_reflected::object_kind::ed_graph,
                                                    root_classification.class_path);
    if (!reflected) {
        return std::unexpected(reflected.error());
    }

    Network network;
    network.graph_export_index = export_index;
    extract_graph_fields(package, *reflected, network.graph);
    const blueprint_reflected::ReflectedTag* nodes_tag =
        blueprint_reflected::find_tag(*reflected, blueprint_reflected::ReflectedField::nodes);
    if (nodes_tag == nullptr) {
        network.state = GraphState::empty;
        return network;
    }
    network.has_nodes_property = true;
    if (nodes_tag->state != blueprint_reflected::ReflectedTagState::decoded ||
        nodes_tag->document.nodes.empty() || nodes_tag->document.nodes[0].kind != GValueKindArray ||
        !blueprint_graph_common::array_type_is_object_array(package, *nodes_tag)) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Graph Nodes property is not a decoded ObjectProperty reference array", GSection));
    }
    const std::vector<std::uint32_t> children =
        blueprint_value::child_nodes(nodes_tag->document, 0U);
    for (const std::uint32_t child : children) {
        const DecodedValueNode* node = blueprint_value::node_at(nodes_tag->document, child);
        if (node == nullptr || !blueprint_graph_common::is_reference_kind(node->kind)) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Graph Nodes array element is not an object reference", GSection));
        }
    }
    network.state = children.empty() ? GraphState::empty : GraphState::nodes;
    if (children.empty()) {
        return network;
    }
    network.nodes.reserve(children.size());
    for (const std::uint32_t child : children) {
        NetworkNode node;
        const ValueResult<std::int32_t> reference =
            blueprint_value::node_to_package_index(nodes_tag->document, child);
        if (!reference) {
            if (is_operational_error(reference.error())) {
                return std::unexpected(reference.error());
            }
            network.graph.node_refs.push_back(0);
            node.state = NodeState::malformed;
            network.nodes.push_back(std::move(node));
            continue;
        }
        network.graph.node_refs.push_back(*reference);
        const std::optional<std::uint32_t> target =
            blueprint_graph_common::local_export_index(package, *reference);
        if (!target.has_value() || *target >= package.exports.size()) {
            node.state = NodeState::malformed;
            network.nodes.push_back(std::move(node));
            continue;
        }
        const Status decoded = decode_node(package, *target, format, node);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        network.nodes.push_back(std::move(node));
    }
    resolve_links(network);
    return network;
}

} // namespace libuasset::blueprint_semantic
