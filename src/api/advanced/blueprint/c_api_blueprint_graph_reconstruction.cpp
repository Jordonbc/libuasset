// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_graph_reconstruction.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_format_resolve.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_graph_reconstruction.h"
#include "blueprint/blueprint_node_native.h"
#include "format/binary_io.h"
#include "package/package_lookup.h"

/** Owned Blueprint graph reconstruction snapshot. */
struct uasset_blueprint_graph_reconstruction {
    libuasset::blueprint_reconstruction::Reconstruction data;
};

namespace {

using libuasset::blueprint_reconstruction::EntryState;
using libuasset::blueprint_reconstruction::Reconstruction;
using libuasset::blueprint_reconstruction::Role;
using libuasset::blueprint_reconstruction::RoleData;
using libuasset::blueprint_reconstruction::RoleEntry;
using libuasset::blueprint_reconstruction::RoleState;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::store_guid_bytes;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_strings;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint";

static_assert(static_cast<std::uint32_t>(Role::ubergraph_pages) ==
                  UASSET_BLUEPRINT_GRAPH_ROLE_UBERGRAPH_PAGES,
              "Role parity: ubergraph_pages");
static_assert(static_cast<std::uint32_t>(Role::function_graphs) ==
                  UASSET_BLUEPRINT_GRAPH_ROLE_FUNCTION_GRAPHS,
              "Role parity: function_graphs");
static_assert(static_cast<std::uint32_t>(Role::event_graphs) ==
                  UASSET_BLUEPRINT_GRAPH_ROLE_EVENT_GRAPHS,
              "Role parity: event_graphs");
static_assert(static_cast<std::uint32_t>(Role::delegate_signature_graphs) ==
                  UASSET_BLUEPRINT_GRAPH_ROLE_DELEGATE_SIGNATURE_GRAPHS,
              "Role parity: delegate_signature_graphs");
static_assert(static_cast<std::uint32_t>(Role::macro_graphs) ==
                  UASSET_BLUEPRINT_GRAPH_ROLE_MACRO_GRAPHS,
              "Role parity: macro_graphs");
static_assert(static_cast<std::uint32_t>(Role::count) == UASSET_BLUEPRINT_GRAPH_ROLE_COUNT,
              "Role parity: count");
static_assert(static_cast<std::uint32_t>(RoleState::absent) == UASSET_BLUEPRINT_GRAPH_ROLE_ABSENT,
              "Role state parity: absent");
static_assert(static_cast<std::uint32_t>(RoleState::empty) == UASSET_BLUEPRINT_GRAPH_ROLE_EMPTY,
              "Role state parity: empty");
static_assert(static_cast<std::uint32_t>(RoleState::resolved) ==
                  UASSET_BLUEPRINT_GRAPH_ROLE_RESOLVED,
              "Role state parity: resolved");
static_assert(static_cast<std::uint32_t>(RoleState::mixed) == UASSET_BLUEPRINT_GRAPH_ROLE_MIXED,
              "Role state parity: mixed");
static_assert(static_cast<std::uint32_t>(RoleState::unsupported) ==
                  UASSET_BLUEPRINT_GRAPH_ROLE_UNSUPPORTED,
              "Role state parity: unsupported");
static_assert(static_cast<std::uint32_t>(EntryState::local_graph) ==
                  UASSET_BLUEPRINT_GRAPH_REF_LOCAL_GRAPH,
              "Entry state parity: local_graph");
static_assert(static_cast<std::uint32_t>(EntryState::local_non_graph) ==
                  UASSET_BLUEPRINT_GRAPH_REF_LOCAL_NON_GRAPH,
              "Entry state parity: local_non_graph");
static_assert(static_cast<std::uint32_t>(EntryState::unresolved_ref) ==
                  UASSET_BLUEPRINT_GRAPH_REF_UNRESOLVED,
              "Entry state parity: unresolved_ref");
static_assert(static_cast<std::uint32_t>(EntryState::malformed_ref) ==
                  UASSET_BLUEPRINT_GRAPH_REF_MALFORMED,
              "Entry state parity: malformed_ref");

/** Validates a role ordinal and returns the resolved role data. */
const RoleData* role_at(const Reconstruction& data, std::uint32_t role) {
    if (role >= static_cast<std::uint32_t>(Role::count) || role >= data.roles.size()) {
        return nullptr;
    }
    return &data.roles[role];
}

/** Resolves a required property/type name or returns a schema error. */
libuasset::ValueResult<libuasset::NameRef> require_name(const libuasset::Package& package,
                                                        std::string_view text) {
    const std::optional<std::size_t> index = libuasset::find_name_index(package, text);
    if (!index.has_value()) {
        return std::unexpected(libuasset::make_error(
            libuasset::ErrorCategory::schema_unresolved,
            "Blueprint graph encode requires the name table to contain property/type names",
            GSection));
    }
    return libuasset::NameRef{static_cast<std::int32_t>(*index), 0};
}

} // namespace

uasset_status uasset_blueprint_decode_graph_reconstruction(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format_or_null,
    uasset_blueprint_graph_reconstruction** out, uasset_error* error) {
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
            libuasset::ValueResult<Reconstruction> decoded =
                libuasset::blueprint_reconstruction::decode_reconstruction(
                    package->package, export_index, *parsed_format);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_blueprint_graph_reconstruction> snapshot =
                std::make_unique<uasset_blueprint_graph_reconstruction>();
            snapshot->data = std::move(*decoded);
            *out = snapshot.release();
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph reconstruction decode failure");
}

uasset_status uasset_blueprint_graph_reconstruction_get_info(
    const uasset_blueprint_graph_reconstruction* reconstruction,
    uasset_blueprint_graph_reconstruction_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (reconstruction == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reconstruction and output are required");
            }
            const Reconstruction& data = reconstruction->data;
            uasset_blueprint_graph_reconstruction_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.blueprint_export_index = data.blueprint_export_index;
            info.blueprint_kind = data.blueprint_kind;
            info.role_count = static_cast<std::uint32_t>(data.roles.size());
            const uasset_status strings =
                make_uasset_strings({{&data.class_path, &info.class_path}}, error);
            if (strings != UASSET_OK) {
                return strings;
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph reconstruction info failure");
}

uasset_status uasset_blueprint_graph_reconstruction_get_role(
    const uasset_blueprint_graph_reconstruction* reconstruction, uint32_t role,
    uasset_blueprint_graph_role_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (reconstruction == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reconstruction and output are required");
            }
            const RoleData* data = role_at(reconstruction->data, role);
            if (data == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Role is out of range");
            }
            uasset_blueprint_graph_role_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.role = role;
            info.state = static_cast<std::uint32_t>(data->state);
            info.ref_count = static_cast<std::uint32_t>(data->entries.size());
            info.has_property = data->has_property ? 1U : 0U;
            for (const RoleEntry& entry : data->entries) {
                switch (entry.state) {
                case EntryState::local_graph:
                    ++info.resolved_graph_count;
                    break;
                case EntryState::local_non_graph:
                    ++info.non_graph_count;
                    break;
                case EntryState::unresolved_ref:
                    ++info.unresolved_count;
                    break;
                default:
                    ++info.malformed_count;
                    break;
                }
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph reconstruction role failure");
}

uasset_status uasset_blueprint_graph_reconstruction_get_ref(
    const uasset_blueprint_graph_reconstruction* reconstruction, uint32_t role,
    uint32_t entry_index, uasset_blueprint_graph_ref_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (reconstruction == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reconstruction and output are required");
            }
            const RoleData* data = role_at(reconstruction->data, role);
            if (data == nullptr || static_cast<std::size_t>(entry_index) >= data->entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Role or entry index is out of range");
            }
            const RoleEntry& entry = data->entries[entry_index];
            uasset_blueprint_graph_ref_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.role = role;
            info.entry_index = entry_index;
            info.state = static_cast<std::uint32_t>(entry.state);
            info.raw_ref = entry.raw_ref;
            info.export_index = entry.export_index;
            libuasset::c_api_blueprint_detail::fill_class_fields(
                entry.classification, info.family, info.payload_kind, info.exact, info.derived,
                info.documented_native);
            const uasset_status strings =
                make_uasset_strings({{&entry.classification.class_path, &info.class_path}}, error);
            if (strings != UASSET_OK) {
                return strings;
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph reconstruction reference failure");
}

uasset_status uasset_blueprint_graph_reconstruction_get_graph(
    const uasset_blueprint_graph_reconstruction* reconstruction, uint32_t role,
    uint32_t entry_index, uasset_blueprint_graph_reconstruction_graph_info* out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (reconstruction == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reconstruction and output are required");
            }
            const RoleData* data = role_at(reconstruction->data, role);
            if (data == nullptr || static_cast<std::size_t>(entry_index) >= data->entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Role or entry index is out of range");
            }
            const RoleEntry& entry = data->entries[entry_index];
            if (entry.state != EntryState::local_graph) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Role entry is not a resolved local graph family export");
            }
            const libuasset::blueprint_semantic::Network& network = entry.network;
            const libuasset::blueprint_semantic::GraphReflected& graph = network.graph;
            uasset_blueprint_graph_reconstruction_graph_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.role = role;
            info.entry_index = entry_index;
            info.export_index = entry.export_index;
            libuasset::c_api_blueprint_detail::fill_class_fields(
                entry.classification, info.graph_family, info.graph_payload_kind, info.exact,
                info.derived, info.documented_native);
            info.schema_ref = graph.schema_ref;
            info.node_ref_count = static_cast<std::uint32_t>(graph.node_refs.size());
            info.subgraph_ref_count = static_cast<std::uint32_t>(graph.subgraph_refs.size());
            info.semantic_state = static_cast<std::uint32_t>(network.state);
            info.node_count = static_cast<std::uint32_t>(network.nodes.size());
            info.pin_count = 0U;
            for (const libuasset::blueprint_semantic::NetworkNode& node : network.nodes) {
                switch (node.state) {
                case libuasset::blueprint_semantic::NodeState::decoded:
                    ++info.decoded_node_count;
                    break;
                case libuasset::blueprint_semantic::NodeState::pins_unavailable:
                    ++info.pins_unavailable_node_count;
                    break;
                case libuasset::blueprint_semantic::NodeState::unsupported_class:
                    ++info.unsupported_node_count;
                    break;
                default:
                    ++info.malformed_node_count;
                    break;
                }
                info.pin_count += static_cast<std::uint32_t>(node.pins.size());
            }
            info.unresolved_link_count = network.unresolved_link_count;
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
            info.has_nodes_property = network.has_nodes_property ? 1U : 0U;
            if (graph.has_graph_guid) {
                store_guid_bytes(graph.graph_guid, info.graph_guid);
            }
            if (graph.has_interface_guid) {
                store_guid_bytes(graph.interface_guid, info.interface_guid);
            }
            const uasset_status strings =
                make_uasset_strings({{&entry.classification.class_path, &info.class_path}}, error);
            if (strings != UASSET_OK) {
                return strings;
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph reconstruction graph failure");
}

void uasset_blueprint_graph_reconstruction_info_release(
    uasset_blueprint_graph_reconstruction_info* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->class_path);
    std::memset(value, 0, sizeof(*value));
}

void uasset_blueprint_graph_ref_info_release(uasset_blueprint_graph_ref_info* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->class_path);
    std::memset(value, 0, sizeof(*value));
}

void uasset_blueprint_graph_reconstruction_graph_info_release(
    uasset_blueprint_graph_reconstruction_graph_info* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->class_path);
    std::memset(value, 0, sizeof(*value));
}

uasset_status uasset_blueprint_encode_graph_reflected_payload(
    uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_graph_reflected_desc* desc, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, descriptor and outputs are required");
            }
            if (desc->struct_size != 0U &&
                desc->struct_size < static_cast<std::uint32_t>(sizeof(*desc))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Graph reflected descriptor struct_size is too small");
            }
            if (desc->reserved[0] != 0U || desc->reserved[1] != 0U || desc->reserved[2] != 0U ||
                desc->reserved[3] != 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Graph reflected descriptor reserved bytes must be zero");
            }
            if (desc->include_marker > 1U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "include_marker must be 0 or 1");
            }
            const libuasset::Package& internal = package->package;
            struct BuiltField {
                uasset_property_tag_desc tag{};
                libuasset::NameRef names[3]{};
                uasset_property_type_node nodes[3]{};
                std::vector<std::uint8_t> value;
            };
            std::vector<BuiltField> built;
            built.reserve(16U);
            const auto add_array = [&](std::string_view property, bool has_array,
                                       const int32_t* refs, uint32_t count) -> uasset_status {
                if (!has_array) {
                    return UASSET_OK;
                }
                if (count > 0U && refs == nullptr) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Graph role reference array is NULL");
                }
                const libuasset::ValueResult<libuasset::NameRef> prop_name =
                    require_name(internal, property);
                const libuasset::ValueResult<libuasset::NameRef> array_type =
                    require_name(internal, "ArrayProperty");
                const libuasset::ValueResult<libuasset::NameRef> object_type =
                    require_name(internal, "ObjectProperty");
                if (!prop_name || !array_type || !object_type) {
                    return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                                "Graph role encode requires property/type names in the name table");
                }
                BuiltField field;
                field.names[0] = *prop_name;
                field.names[1] = *array_type;
                field.names[2] = *object_type;
                field.nodes[0].name.index = static_cast<std::int32_t>(field.names[1].index);
                field.nodes[0].inner_count = 1U;
                field.nodes[1].name.index = static_cast<std::int32_t>(field.names[2].index);
                field.nodes[1].inner_count = 0U;
                field.tag.struct_size = static_cast<std::uint32_t>(sizeof(field.tag));
                field.tag.name.index = static_cast<std::int32_t>(field.names[0].index);
                field.tag.type_nodes = field.nodes;
                field.tag.type_node_count = 2U;
                libuasset::BinaryWriter writer(internal.byte_swapped);
                writer.write_i32(static_cast<std::int32_t>(count));
                for (uint32_t index = 0U; index < count; ++index) {
                    writer.write_i32(refs[index]);
                }
                field.value = writer.take_bytes();
                built.push_back(std::move(field));
                return UASSET_OK;
            };
            const auto has_refs = [](const int32_t* refs, uint32_t count) {
                return refs != nullptr || count > 0U;
            };
            uasset_status status = add_array(
                "UbergraphPages", has_refs(desc->ubergraph_pages, desc->ubergraph_pages_count),
                desc->ubergraph_pages, desc->ubergraph_pages_count);
            if (status != UASSET_OK) {
                return status;
            }
            status = add_array("FunctionGraphs",
                               has_refs(desc->function_graphs, desc->function_graphs_count),
                               desc->function_graphs, desc->function_graphs_count);
            if (status != UASSET_OK) {
                return status;
            }
            status =
                add_array("EventGraphs", has_refs(desc->event_graphs, desc->event_graphs_count),
                          desc->event_graphs, desc->event_graphs_count);
            if (status != UASSET_OK) {
                return status;
            }
            status = add_array(
                "DelegateSignatureGraphs",
                has_refs(desc->delegate_signature_graphs, desc->delegate_signature_graphs_count),
                desc->delegate_signature_graphs, desc->delegate_signature_graphs_count);
            if (status != UASSET_OK) {
                return status;
            }
            status =
                add_array("MacroGraphs", has_refs(desc->macro_graphs, desc->macro_graphs_count),
                          desc->macro_graphs, desc->macro_graphs_count);
            if (status != UASSET_OK) {
                return status;
            }
            if (desc->has_schema) {
                const libuasset::ValueResult<libuasset::NameRef> prop_name =
                    require_name(internal, "Schema");
                const libuasset::ValueResult<libuasset::NameRef> object_type =
                    require_name(internal, "ObjectProperty");
                if (!prop_name || !object_type) {
                    return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                                "Graph encode requires Schema/ObjectProperty names");
                }
                BuiltField field;
                field.names[0] = *prop_name;
                field.names[1] = *object_type;
                field.nodes[0].name.index = static_cast<std::int32_t>(field.names[1].index);
                field.tag.struct_size = static_cast<std::uint32_t>(sizeof(field.tag));
                field.tag.name.index = static_cast<std::int32_t>(field.names[0].index);
                field.tag.type_nodes = field.nodes;
                field.tag.type_node_count = 1U;
                libuasset::BinaryWriter writer(internal.byte_swapped);
                writer.write_i32(desc->schema_ref);
                field.value = writer.take_bytes();
                built.push_back(std::move(field));
            }
            if (desc->has_nodes) {
                status = add_array("Nodes", true, desc->node_refs, desc->node_ref_count);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            if (desc->has_subgraphs) {
                status =
                    add_array("SubGraphs", true, desc->subgraph_refs, desc->subgraph_ref_count);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            const auto add_bool = [&](std::string_view property, bool present,
                                      bool value) -> uasset_status {
                if (!present) {
                    return UASSET_OK;
                }
                const libuasset::ValueResult<libuasset::NameRef> prop_name =
                    require_name(internal, property);
                const libuasset::ValueResult<libuasset::NameRef> bool_type =
                    require_name(internal, "BoolProperty");
                if (!prop_name || !bool_type) {
                    return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                                "Graph encode requires BoolProperty names in the name table");
                }
                BuiltField field;
                field.names[0] = *prop_name;
                field.names[1] = *bool_type;
                field.nodes[0].name.index = static_cast<std::int32_t>(field.names[1].index);
                field.tag.struct_size = static_cast<std::uint32_t>(sizeof(field.tag));
                field.tag.name.index = static_cast<std::int32_t>(field.names[0].index);
                field.tag.type_nodes = field.nodes;
                field.tag.type_node_count = 1U;
                field.tag.bool_true = value ? 1U : 0U;
                built.push_back(std::move(field));
                return UASSET_OK;
            };
            status = add_bool("bEditable", desc->has_editable != 0U, desc->editable != 0U);
            if (status != UASSET_OK) {
                return status;
            }
            status = add_bool("bAllowDeletion", desc->has_allow_deletion != 0U,
                              desc->allow_deletion != 0U);
            if (status != UASSET_OK) {
                return status;
            }
            status = add_bool("bAllowRenaming", desc->has_allow_renaming != 0U,
                              desc->allow_renaming != 0U);
            if (status != UASSET_OK) {
                return status;
            }
            const auto add_guid = [&](std::string_view property, bool present,
                                      const uint8_t bytes[16]) -> uasset_status {
                if (!present) {
                    return UASSET_OK;
                }
                const libuasset::ValueResult<libuasset::NameRef> prop_name =
                    require_name(internal, property);
                const libuasset::ValueResult<libuasset::NameRef> struct_type =
                    require_name(internal, "StructProperty");
                const libuasset::ValueResult<libuasset::NameRef> guid_type =
                    require_name(internal, "Guid");
                const libuasset::ValueResult<libuasset::NameRef> core_type =
                    require_name(internal, "/Script/CoreUObject");
                if (!prop_name || !struct_type || !guid_type || !core_type) {
                    return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                                "Graph encode requires StructProperty/Guid/CoreUObject names");
                }
                BuiltField field;
                field.names[0] = *prop_name;
                field.names[1] = *struct_type;
                field.names[2] = *guid_type;
                field.nodes[0].name.index = static_cast<std::int32_t>(field.names[1].index);
                field.nodes[0].inner_count = 1U;
                field.nodes[1].name.index = static_cast<std::int32_t>(field.names[2].index);
                field.nodes[1].inner_count = 1U;
                field.nodes[2].name.index = static_cast<std::int32_t>(core_type->index);
                field.nodes[2].inner_count = 0U;
                field.tag.struct_size = static_cast<std::uint32_t>(sizeof(field.tag));
                field.tag.name.index = static_cast<std::int32_t>(field.names[0].index);
                field.tag.type_nodes = field.nodes;
                field.tag.type_node_count = 3U;
                field.tag.binary_or_native_serialize = 1U;
                libuasset::BinaryWriter writer(internal.byte_swapped);
                writer.write_guid(libuasset::c_api_blueprint_detail::load_guid_bytes(bytes));
                field.value = writer.take_bytes();
                built.push_back(std::move(field));
                return UASSET_OK;
            };
            status = add_guid("GraphGuid", desc->has_graph_guid != 0U, desc->graph_guid);
            if (status != UASSET_OK) {
                return status;
            }
            status =
                add_guid("InterfaceGuid", desc->has_interface_guid != 0U, desc->interface_guid);
            if (status != UASSET_OK) {
                return status;
            }
            for (BuiltField& field : built) {
                /* Rebind type-node pointers after BuiltField moves into the vector. */
                field.tag.type_nodes = field.nodes;
            }
            std::vector<uasset_blueprint_field_value> fields;
            fields.reserve(built.size());
            for (BuiltField& field : built) {
                uasset_blueprint_field_value value{};
                value.field_id = UASSET_BLUEPRINT_FIELD_UNKNOWN;
                value.tag = &field.tag;
                value.value = field.value.empty() ? nullptr : field.value.data();
                value.value_size = field.value.size();
                fields.push_back(value);
            }
            return uasset_blueprint_encode_graph_payload(
                package, format, fields.empty() ? nullptr : fields.data(), fields.size(), nullptr,
                0U, nullptr, 0U, desc->include_marker, desc->marker_guid_words, out_data, out_size,
                error);
        },
        GSection, "Unexpected Blueprint graph reflected payload encode failure");
}

void uasset_blueprint_graph_reconstruction_release(
    uasset_blueprint_graph_reconstruction* reconstruction) {
    delete reconstruction;
}
