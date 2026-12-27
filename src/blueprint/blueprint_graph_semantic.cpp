// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_graph_semantic.h"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "blueprint/blueprint_reflected.h"
#include "blueprint/blueprint_value_node.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/object_property_frame.h"
#include "property/property_values.h"

namespace libuasset::blueprint_semantic {
namespace {

constexpr const char* GSection = "blueprint";

constexpr std::int32_t kEdGraphPinOptimizedBlueprints = 4;

/** Copies the private frame metadata shared with reflected parsing. */
blueprint_reflected::ReflectedFrame reflected_frame_from(const ObjectPropertyFrameRead& read) {
    blueprint_reflected::ReflectedFrame frame;
    frame.stream_offset = read.stream_offset;
    frame.stream_length = read.stream_length;
    frame.native_tail_offset = read.native_tail_offset;
    frame.lazy_guid_words[0] = read.lazy_guid.a;
    frame.lazy_guid_words[1] = read.lazy_guid.b;
    frame.lazy_guid_words[2] = read.lazy_guid.c;
    frame.lazy_guid_words[3] = read.lazy_guid.d;
    frame.is_class_default_object = read.is_class_default_object;
    frame.has_lazy_guid_marker = read.has_lazy_guid_marker;
    frame.has_lazy_guid = read.has_lazy_guid;
    frame.class_stream = read.class_stream;
    return frame;
}

/** Returns true for decoded value kinds that represent object references. */
bool is_reference_kind(std::uint32_t kind) {
    return kind == GValueKindObjectRef || kind == GValueKindClassRef ||
           kind == GValueKindInterfaceRef || kind == GValueKindWeakObjectRef ||
           kind == GValueKindLazyObjectRef;
}

/** Checks the Nodes tag type tree for an ArrayProperty(ObjectProperty) type. */
bool nodes_type_is_object_array(const Package& package,
                                const blueprint_reflected::ReflectedTag& tag) {
    bool found_object_child = false;
    if (!tag.tag.type_tree.empty()) {
        for (const TypeNameNode& child : tag.tag.type_tree[0].children) {
            if (package_ascii_name_equal(child.name_text, "ObjectProperty")) {
                found_object_child = true;
                break;
            }
        }
        return found_object_child;
    }
    if (tag.tag.has_legacy_inner_type) {
        const ValueResult<std::string> inner =
            package.names.resolve_utf8(tag.tag.legacy_inner_type);
        if (inner && package_ascii_name_equal(*inner, "ObjectProperty")) {
            return true;
        }
    }
    return false;
}

/** Resolves a raw package reference to a local export index when possible. */
std::optional<std::uint32_t> local_export_index(const Package& package, std::int32_t raw) {
    const PackageIndexClassification classified =
        classify_package_index(raw, static_cast<std::int32_t>(package.export_count()),
                               static_cast<std::int32_t>(package.import_count()));
    if (!classified.valid || classified.kind != PackageIndexKind::local_export ||
        classified.resolved_index < 0) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(classified.resolved_index);
}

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

/** Decodes one UEdGraphNode export and its owning-node Pins array. */
Status decode_node(const Package& package, std::uint32_t export_index,
                   const BlueprintFormat& format, NetworkNode& out) {
    out.export_index = export_index;
    const std::vector<ExportEntry>& exports = package.exports.entries();
    const std::uint32_t kind =
        blueprint_reflected::classify_object_path(package, exports[export_index].class_index);
    if (kind != blueprint_reflected::object_kind::ed_graph_node) {
        out.state = NodeState::unsupported_class;
        return {};
    }
    const ValueResult<std::string> class_path =
        resolve_object_path(package, exports[export_index].class_index, {});
    if (!class_path) {
        if (is_operational_error(class_path.error())) {
            return std::unexpected(class_path.error());
        }
        out.state = NodeState::malformed;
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
    const blueprint_reflected::ReflectedFrame frame = reflected_frame_from(*read);
    ValueResult<blueprint_reflected::ReflectedObject> reflected =
        blueprint_reflected::parse_reflected_object(package, export_index, frame,
                                                    blueprint_reflected::object_kind::ed_graph_node,
                                                    *class_path);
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
    if (format.blueprints_object_version < kEdGraphPinOptimizedBlueprints) {
        out.state = NodeState::pins_unavailable;
        return {};
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        out.state = NodeState::malformed;
        return {};
    }
    if (frame.native_tail_offset > payload.size() || frame.native_tail_offset == payload.size()) {
        out.state = NodeState::malformed;
        return {};
    }
    const std::uint64_t pins_offset = frame.native_tail_offset;
    std::size_t consumed = 0U;
    const std::span<const std::uint8_t> tail =
        payload.subspan(static_cast<std::size_t>(pins_offset));
    ValueResult<DecodedBlueprintPinList> decoded =
        decode_blueprint_pin_array(package, tail, format, consumed);
    if (!decoded) {
        if (is_operational_error(decoded.error())) {
            return std::unexpected(decoded.error());
        }
        out.state = decoded.error().category == ErrorCategory::unsupported_operation
                        ? NodeState::pins_unavailable
                        : NodeState::malformed;
        return {};
    }
    if (consumed != tail.size()) {
        out.state = NodeState::malformed;
        return {};
    }
    const std::int32_t expected_owner = static_cast<std::int32_t>(export_index + 1U);
    for (const DecodedBlueprintPinEntry& entry : decoded->entries) {
        if (!entry.is_null && entry.pin.owning_node != expected_owner) {
            out.state = NodeState::malformed;
            return {};
        }
    }
    out.state = NodeState::decoded;
    out.pins.reserve(decoded->entries.size());
    for (DecodedBlueprintPinEntry& entry : decoded->entries) {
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
    for (NetworkNode& node : network.nodes) {
        for (NetworkPin& pin : node.pins) {
            if (pin.is_null) {
                continue;
            }
            pin.links.reserve(pin.pin.linked_to.entries.size());
            for (const DecodedBlueprintPinRef& ref : pin.pin.linked_to.entries) {
                NetworkLink link;
                if (ref.kind == BlueprintPinRefKind::null_reference) {
                    link.is_null = true;
                    pin.links.push_back(link);
                    continue;
                }
                link.owning_node = ref.owning_node;
                link.pin_id = ref.pin_id;
                const std::map<std::pair<std::int32_t, std::string>, Location>::iterator found =
                    index.find(std::make_pair(ref.owning_node, guid_key(ref.pin_id)));
                if (found != index.end() && !found->second.ambiguous) {
                    link.resolved = true;
                    link.node_index = found->second.node_index;
                    link.pin_index = found->second.pin_index;
                } else {
                    ++network.unresolved_link_count;
                }
                pin.links.push_back(link);
            }
        }
    }
}

} // namespace

ValueResult<Network> decode_network(const Package& package, std::uint32_t export_index,
                                    const BlueprintFormat& format) {
    if (export_index >= package.exports.entries().size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports.entries()[export_index];
    const std::uint32_t root_kind =
        blueprint_reflected::classify_object_path(package, entry.class_index);
    if (root_kind != blueprint_reflected::object_kind::ed_graph) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Graph network root export is not a UEdGraph", GSection));
    }
    const ValueResult<std::string> class_path = resolve_object_path(package, entry.class_index, {});
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    const ValueResult<ObjectPropertyFrameRead> read =
        read_export_property_frame(package, export_index);
    if (!read) {
        return std::unexpected(read.error());
    }
    const blueprint_reflected::ReflectedFrame frame = reflected_frame_from(*read);
    ValueResult<blueprint_reflected::ReflectedObject> reflected =
        blueprint_reflected::parse_reflected_object(package, export_index, frame, root_kind,
                                                    *class_path);
    if (!reflected) {
        return std::unexpected(reflected.error());
    }

    Network network;
    network.graph_export_index = export_index;
    const blueprint_reflected::ReflectedTag* nodes_tag =
        blueprint_reflected::find_tag(*reflected, blueprint_reflected::ReflectedField::nodes);
    if (nodes_tag == nullptr) {
        network.state = GraphState::empty;
        return network;
    }
    network.has_nodes_property = true;
    if (nodes_tag->state != blueprint_reflected::ReflectedTagState::decoded ||
        nodes_tag->document.nodes.empty() || nodes_tag->document.nodes[0].kind != GValueKindArray ||
        !nodes_type_is_object_array(package, *nodes_tag)) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Graph Nodes property is not a decoded ObjectProperty reference array", GSection));
    }
    const std::vector<std::uint32_t> children =
        blueprint_value::child_nodes(nodes_tag->document, 0U);
    for (const std::uint32_t child : children) {
        const DecodedValueNode* node = blueprint_value::node_at(nodes_tag->document, child);
        if (node == nullptr || !is_reference_kind(node->kind)) {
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
            node.state = NodeState::malformed;
            network.nodes.push_back(std::move(node));
            continue;
        }
        const std::optional<std::uint32_t> target = local_export_index(package, *reference);
        if (!target.has_value() || *target >= package.exports.entries().size()) {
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
