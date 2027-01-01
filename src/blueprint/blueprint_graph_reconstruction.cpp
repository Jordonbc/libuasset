// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_graph_reconstruction.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "blueprint/blueprint_graph_common.h"
#include "blueprint/blueprint_object_constants.h"
#include "blueprint/blueprint_reflected.h"
#include "blueprint/blueprint_value_node.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/object_property_frame.h"
#include "property/property_values.h"

namespace libuasset::blueprint_reconstruction {
namespace {

constexpr const char* GSection = "blueprint";

/** Decodes one role array tag into explicit entries and states. */
Status decode_role(const Package& package, const blueprint_reflected::ReflectedObject& object,
                   blueprint_reflected::ReflectedField field, const BlueprintFormat& format,
                   RoleData& out) {
    const blueprint_reflected::ReflectedTag* tag = blueprint_reflected::find_tag(object, field);
    if (tag == nullptr) {
        out.state = RoleState::absent;
        return {};
    }
    out.has_property = true;
    if (tag->state != blueprint_reflected::ReflectedTagState::decoded ||
        tag->document.nodes.empty()) {
        out.state = RoleState::unsupported;
        return {};
    }
    if (tag->document.nodes[0].kind != GValueKindArray) {
        out.state = RoleState::unsupported;
        return {};
    }
    if (!blueprint_graph_common::array_type_is_object_array(package, *tag)) {
        out.state = RoleState::unsupported;
        return {};
    }
    const std::vector<std::uint32_t> children = blueprint_value::child_nodes(tag->document, 0U);
    if (children.empty()) {
        out.state = RoleState::empty;
        return {};
    }
    bool all_graph = true;
    out.entries.reserve(children.size());
    for (const std::uint32_t child : children) {
        RoleEntry entry;
        const DecodedValueNode* node = blueprint_value::node_at(tag->document, child);
        if (node == nullptr || !blueprint_graph_common::is_reference_kind(node->kind)) {
            entry.state = EntryState::malformed_ref;
            all_graph = false;
            out.entries.push_back(std::move(entry));
            continue;
        }
        const ValueResult<std::int32_t> reference =
            blueprint_value::node_to_package_index(tag->document, child);
        if (!reference) {
            entry.state = EntryState::malformed_ref;
            all_graph = false;
            out.entries.push_back(std::move(entry));
            continue;
        }
        entry.raw_ref = *reference;
        const std::optional<std::uint32_t> target =
            blueprint_graph_common::local_export_index(package, *reference);
        if (!target.has_value() || *target >= package.exports.size()) {
            entry.state = EntryState::unresolved_ref;
            all_graph = false;
            out.entries.push_back(std::move(entry));
            continue;
        }
        entry.export_index = *target;
        entry.classification = blueprint_native::classify_class(
            package, package.exports[*target].class_index, nullptr);
        if (entry.classification.error.category != ErrorCategory::none) {
            entry.state = EntryState::malformed_ref;
            all_graph = false;
            out.entries.push_back(std::move(entry));
            continue;
        }
        if (entry.classification.family != blueprint_native::ClassFamily::graph) {
            entry.state = EntryState::local_non_graph;
            all_graph = false;
            out.entries.push_back(std::move(entry));
            continue;
        }
        entry.state = EntryState::local_graph;
        ValueResult<blueprint_semantic::Network> network =
            blueprint_semantic::decode_network(package, *target, format);
        if (!network) {
            if (network.error().category == ErrorCategory::internal_error) {
                return std::unexpected(network.error());
            }
            entry.state = EntryState::malformed_ref;
            all_graph = false;
            out.entries.push_back(std::move(entry));
            continue;
        }
        entry.network = std::move(*network);
        out.entries.push_back(std::move(entry));
    }
    out.state =
        all_graph && out.entries.size() == children.size() ? RoleState::resolved : RoleState::mixed;
    return {};
}

/** Returns the reflected field identity for one role ordinal. */
blueprint_reflected::ReflectedField role_field(Role role) {
    switch (role) {
    case Role::ubergraph_pages:
        return blueprint_reflected::ReflectedField::ubergraph_pages;
    case Role::function_graphs:
        return blueprint_reflected::ReflectedField::function_graphs;
    case Role::event_graphs:
        return blueprint_reflected::ReflectedField::event_graphs;
    case Role::delegate_signature_graphs:
        return blueprint_reflected::ReflectedField::delegate_signature_graphs;
    case Role::macro_graphs:
        return blueprint_reflected::ReflectedField::macro_graphs;
    case Role::count:
        break;
    }
    return blueprint_reflected::ReflectedField::unknown;
}

} // namespace

ValueResult<Reconstruction> decode_reconstruction(const Package& package,
                                                  std::uint32_t export_index,
                                                  const BlueprintFormat& format) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const std::uint32_t kind = blueprint_reflected::classify_object_path(
        package, package.exports[export_index].class_index);
    if (kind != blueprint_reflected::object_kind::blueprint &&
        kind != blueprint_reflected::object_kind::anim_blueprint &&
        kind != blueprint_reflected::object_kind::widget_blueprint) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Graph reconstruction root export is not a proven UBlueprint family object", GSection));
    }
    ValueResult<std::string> class_path =
        resolve_object_path(package, package.exports[export_index].class_index, {});
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    const ValueResult<ObjectPropertyFrameRead> read =
        read_export_property_frame(package, export_index);
    if (!read) {
        return std::unexpected(read.error());
    }
    const blueprint_reflected::ReflectedFrame frame =
        blueprint_graph_common::reflected_frame_from(*read);
    ValueResult<blueprint_reflected::ReflectedObject> reflected =
        blueprint_reflected::parse_reflected_object(package, export_index, frame, kind,
                                                    *class_path);
    if (!reflected) {
        return std::unexpected(reflected.error());
    }
    Reconstruction result;
    result.blueprint_export_index = export_index;
    result.blueprint_kind = kind;
    result.class_path = *class_path;
    result.roles.resize(static_cast<std::size_t>(Role::count));
    for (std::uint32_t ordinal = 0U; ordinal < static_cast<std::uint32_t>(Role::count); ++ordinal) {
        const Status decoded =
            decode_role(package, *reflected, role_field(static_cast<Role>(ordinal)), format,
                        result.roles[ordinal]);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
    }
    return result;
}

} // namespace libuasset::blueprint_reconstruction
