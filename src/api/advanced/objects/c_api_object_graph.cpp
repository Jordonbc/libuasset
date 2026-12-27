// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_graph.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/advanced/objects/c_api_object_payload_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "objects/object_graph.h"

/** Owned object graph snapshot handle. */
struct uasset_object_graph {
    libuasset::ObjectGraphSnapshot snapshot;
};

namespace {

constexpr const char* GSection = "object-graph";

using libuasset::ObjectGraphEdgeRecord;
using libuasset::ObjectGraphNodeRecord;
using libuasset::ObjectGraphSnapshot;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Converts one private NameRef into its public C representation. */
uasset_name_ref public_name(const libuasset::NameRef& reference) noexcept {
    uasset_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Translates one private node record into its public C descriptor. */
uasset_object_graph_node_info to_public_node(const ObjectGraphNodeRecord& node) noexcept {
    uasset_object_graph_node_info result{};
    result.struct_size = static_cast<uint32_t>(sizeof(result));
    result.is_export = node.is_export ? 1U : 0U;
    result.table_index = node.table_index;
    result.package_index = node.package_index;
    result.class_ref = node.class_ref;
    result.super_ref = node.super_ref;
    result.template_ref = node.template_ref;
    result.outer_ref = node.outer_ref;
    result.object_flags = node.object_flags;
    result.payload_size = node.payload_size;
    result.object_name = public_name(node.object_name);
    result.import_class_package = public_name(node.import_class_package);
    result.import_class_name = public_name(node.import_class_name);
    result.has_outer = node.outer_ref != 0 ? 1U : 0U;
    result.is_subobject = node.is_subobject ? 1U : 0U;
    result.outer_chain_cycle = node.outer_chain_cycle ? 1U : 0U;
    result.is_class_default_object = node.is_class_default_object ? 1U : 0U;
    result.script_scanned = node.script_scanned ? 1U : 0U;
    result.has_lazy_guid_marker = node.has_lazy_guid_marker ? 1U : 0U;
    result.has_lazy_guid = node.has_lazy_guid ? 1U : 0U;
    for (std::size_t word = 0U; word < 4U; ++word) {
        result.lazy_guid_words[word] = node.lazy_guid_words[word];
    }
    result.lazy_guid_marker_offset = node.lazy_guid_marker_offset;
    result.lazy_guid_marker_size = node.lazy_guid_marker_size;
    result.lazy_guid_state = static_cast<uint32_t>(node.lazy_guid_state);
    result.class_ref_resolution = static_cast<uint32_t>(node.class_ref_resolution);
    result.super_ref_resolution = static_cast<uint32_t>(node.super_ref_resolution);
    result.template_ref_resolution = static_cast<uint32_t>(node.template_ref_resolution);
    result.outer_ref_resolution = static_cast<uint32_t>(node.outer_ref_resolution);
    result.object_path_resolved = node.object_path_resolved ? 1U : 0U;
    return result;
}

/** Translates one private edge record into its public C descriptor. */
uasset_object_graph_edge_info to_public_edge(const ObjectGraphEdgeRecord& edge) noexcept {
    uasset_object_graph_edge_info result{};
    result.struct_size = static_cast<uint32_t>(sizeof(result));
    result.source_export_index = edge.source_export_index;
    result.property_ordinal = edge.property_ordinal;
    result.value_node_index = edge.value_node_index;
    result.native_field = static_cast<uint32_t>(edge.native_field);
    result.native_entry_index = edge.native_entry_index;
    result.kind = static_cast<uint32_t>(edge.kind);
    result.target_resolution = static_cast<uint32_t>(edge.target_resolution);
    result.target_package_index = edge.target_package_index;
    result.property_name = public_name(edge.property_name);
    std::memcpy(result.property_guid, edge.property_guid, sizeof(result.property_guid));
    result.target_is_valid = edge.target_is_valid ? 1U : 0U;
    result.has_property_guid = edge.has_property_guid ? 1U : 0U;
    result.soft_path_table_index = edge.soft_path_table_index;
    result.soft_package_name = public_name(edge.soft_package_name);
    result.soft_asset_name = public_name(edge.soft_asset_name);
    result.has_soft_path_names = edge.has_soft_path_names ? 1U : 0U;
    result.has_soft_path_table_index = edge.has_soft_path_table_index ? 1U : 0U;
    return result;
}

uasset_status require_graph(const uasset_object_graph* graph, uasset_error* error) noexcept {
    if (graph == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Object graph is required",
                            GSection);
    }
    return UASSET_OK;
}

/** Translates a private graph error without allocating. */
uasset_status status_of(uasset_error* error, const libuasset::Error& source) noexcept {
    return libuasset::c_api_detail::set_bounded_error(
        error, libuasset::c_api_detail::status_from_category(source.category), source.message,
        source.section);
}

/** Validates optional graph build options and extracts the duplication flag. */
uasset_status parse_graph_options(const uasset_object_graph_build_options* options,
                                  bool& out_duplicate_archive, uasset_error* error) {
    out_duplicate_archive = false;
    if (options == nullptr) {
        return UASSET_OK;
    }
    const std::uint32_t minimum_size =
        static_cast<std::uint32_t>(sizeof(uasset_object_graph_build_options));
    if (options->struct_size != 0U && options->struct_size < minimum_size) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_object_graph_build_options struct_size is too small", GSection);
    }
    if (options->duplicate_archive > 1U || options->reserved[0] != 0U ||
        options->reserved[1] != 0U || options->reserved[2] != 0U) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_object_graph_build_options fields are invalid", GSection);
    }
    out_duplicate_archive = options->duplicate_archive != 0U;
    return UASSET_OK;
}

/** Builds a graph after validating common arguments and options. */
uasset_status build_graph_checked(const uasset_package* package,
                                  const uasset_object_graph_build_options* options,
                                  uasset_object_graph** out_graph, uasset_error* error) {
    if (package == nullptr || out_graph == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output graph are required", GSection);
    }
    bool duplicate_archive = false;
    const uasset_status option_status = parse_graph_options(options, duplicate_archive, error);
    if (option_status != UASSET_OK) {
        return option_status;
    }
    ValueResult<ObjectGraphSnapshot> built =
        libuasset::build_object_graph(package->package, duplicate_archive);
    if (!built) {
        return set_error(error, built.error());
    }
    std::unique_ptr<uasset_object_graph> result = std::make_unique<uasset_object_graph>();
    result->snapshot = std::move(*built);
    *out_graph = result.release();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_build_object_graph(const uasset_package* package,
                                                uasset_object_graph** out_graph,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status { return build_graph_checked(package, nullptr, out_graph, error); },
        GSection, "Unexpected object graph construction failure");
}

uasset_status uasset_package_build_object_graph_with_options(
    const uasset_package* package, const uasset_object_graph_build_options* options,
    uasset_object_graph** out_graph, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status { return build_graph_checked(package, options, out_graph, error); },
        GSection, "Unexpected object graph construction failure");
}

uint32_t uasset_object_graph_export_count(const uasset_object_graph* graph) {
    return graph == nullptr ? 0U : static_cast<uint32_t>(graph->snapshot.exports.size());
}

uint32_t uasset_object_graph_import_count(const uasset_object_graph* graph) {
    return graph == nullptr ? 0U : static_cast<uint32_t>(graph->snapshot.imports.size());
}

uasset_status uasset_object_graph_get_export_node(const uasset_object_graph* graph,
                                                  uint32_t export_index,
                                                  uasset_object_graph_node_info* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || export_index >= graph->snapshot.exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid export node or output", GSection);
            }
            *out = to_public_node(graph->snapshot.exports[export_index]);
            return UASSET_OK;
        },
        GSection, "Unexpected object graph export node read failure");
}

uasset_status uasset_object_graph_get_export_payload_boundaries(
    const uasset_object_graph* graph, uint32_t export_index, uasset_object_payload_info* out_info,
    uint8_t* out_found, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_info == nullptr || out_found == nullptr ||
                export_index >= graph->snapshot.exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid export index or boundary outputs", GSection);
            }
            const bool present =
                export_index < graph->snapshot.export_payload_info_present.size() &&
                graph->snapshot.export_payload_info_present[export_index] != 0U;
            if (present) {
                *out_info = libuasset::c_api_detail::project_object_payload_info(
                    graph->snapshot.export_payload_infos[export_index]);
                out_info->struct_size = sizeof(*out_info);
                *out_found = 1U;
            } else {
                *out_info = uasset_object_payload_info{};
                out_info->struct_size = sizeof(*out_info);
                *out_found = 0U;
            }
            return UASSET_OK;
        },
        GSection, "Unexpected object graph boundary read failure");
}

uasset_status uasset_object_graph_get_import_node(const uasset_object_graph* graph,
                                                  uint32_t import_index,
                                                  uasset_object_graph_node_info* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || import_index >= graph->snapshot.imports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid import node or output", GSection);
            }
            *out = to_public_node(graph->snapshot.imports[import_index]);
            return UASSET_OK;
        },
        GSection, "Unexpected object graph import node read failure");
}

uasset_status uasset_object_graph_get_outer_chain(const uasset_object_graph* graph,
                                                  int32_t package_index, int32_t* out_links,
                                                  uint32_t capacity, uint32_t* out_count,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_count == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output count is required", GSection);
            }
            ValueResult<std::vector<int32_t>> chain =
                libuasset::resolve_outer_chain(graph->snapshot, package_index);
            if (!chain) {
                return status_of(error, chain.error());
            }
            const uint32_t length = static_cast<uint32_t>(chain->size());
            *out_count = length;
            if (out_links == nullptr) {
                return UASSET_OK;
            }
            if (capacity < length) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Outer chain capacity is too small", GSection);
            }
            for (std::size_t index = 0U; index < chain->size(); ++index) {
                out_links[index] = (*chain)[index];
            }
            return UASSET_OK;
        },
        GSection, "Unexpected object graph outer chain lookup failure");
}

uasset_status uasset_object_graph_child_export_count(const uasset_object_graph* graph,
                                                     int32_t outer_package_index,
                                                     uint32_t* out_count, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_count == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Output count is required", GSection);
            }
            *out_count = libuasset::count_child_exports(graph->snapshot, outer_package_index);
            return UASSET_OK;
        },
        GSection, "Unexpected object graph child export count failure");
}

uasset_status uasset_object_graph_get_child_export(const uasset_object_graph* graph,
                                                   int32_t outer_package_index, uint32_t ordinal,
                                                   uint32_t* out_export_index,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_export_index == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index output is required", GSection);
            }
            ValueResult<std::uint32_t> child =
                libuasset::find_child_export(graph->snapshot, outer_package_index, ordinal);
            if (!child) {
                return status_of(error, child.error());
            }
            *out_export_index = *child;
            return UASSET_OK;
        },
        GSection, "Unexpected object graph child export lookup failure");
}

uasset_status uasset_object_graph_find_class_default_object(const uasset_object_graph* graph,
                                                            int32_t class_package_index,
                                                            uint32_t* out_export_index,
                                                            uint8_t* out_found,
                                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_export_index == nullptr || out_found == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Outputs are required",
                                    GSection);
            }
            *out_found = 0U;
            const std::uint32_t linked =
                libuasset::find_class_default_object(graph->snapshot, class_package_index);
            if (linked < graph->snapshot.exports.size()) {
                *out_export_index = linked;
                *out_found = 1U;
            }
            return UASSET_OK;
        },
        GSection, "Unexpected object graph default object lookup failure");
}

uasset_status uasset_object_graph_get_default_object_class(const uasset_object_graph* graph,
                                                           uint32_t cdo_export_index,
                                                           int32_t* out_class_package_index,
                                                           uint8_t* out_found,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_class_package_index == nullptr || out_found == nullptr ||
                cdo_export_index >= graph->snapshot.exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid default object export or output", GSection);
            }
            *out_found = 0U;
            if (!graph->snapshot.exports[cdo_export_index].is_class_default_object) {
                return UASSET_OK;
            }
            ValueResult<std::int32_t> class_ref =
                libuasset::default_object_class(graph->snapshot, cdo_export_index);
            if (!class_ref) {
                return status_of(error, class_ref.error());
            }
            *out_class_package_index = *class_ref;
            *out_found = 1U;
            return UASSET_OK;
        },
        GSection, "Unexpected object graph default object class read failure");
}

uasset_status uasset_object_graph_get_object_path(const uasset_object_graph* graph,
                                                  int32_t package_index, uasset_string* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "String output is required", GSection);
            }
            ValueResult<std::string> path =
                libuasset::object_path_for(graph->snapshot, package_index);
            if (!path) {
                return status_of(error, path.error());
            }
            return make_uasset_string(*path, out, error);
        },
        GSection, "Unexpected object path conversion failure");
}

uint32_t uasset_object_graph_edge_count(const uasset_object_graph* graph) {
    return graph == nullptr ? 0U : static_cast<uint32_t>(graph->snapshot.edges.size());
}

uasset_status uasset_object_graph_get_edge(const uasset_object_graph* graph, uint32_t edge_index,
                                           uasset_object_graph_edge_info* out,
                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || edge_index >= graph->snapshot.edges.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid edge index or output", GSection);
            }
            *out = to_public_edge(graph->snapshot.edges[edge_index]);
            return UASSET_OK;
        },
        GSection, "Unexpected object graph edge read failure");
}

uint32_t uasset_object_graph_export_edge_count(const uasset_object_graph* graph,
                                               uint32_t export_index) {
    if (graph == nullptr || export_index >= graph->snapshot.export_edge_ranges.size()) {
        return 0U;
    }
    return graph->snapshot.export_edge_ranges[export_index].second;
}

uasset_status uasset_object_graph_get_export_edge(const uasset_object_graph* graph,
                                                  uint32_t export_index, uint32_t ordinal,
                                                  uasset_object_graph_edge_info* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || export_index >= graph->snapshot.export_edge_ranges.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid export or output", GSection);
            }
            const std::pair<std::uint32_t, std::uint32_t>& range =
                graph->snapshot.export_edge_ranges[export_index];
            if (ordinal >= range.second) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Edge ordinal is out of range", GSection);
            }
            *out = to_public_edge(graph->snapshot.edges[range.first + ordinal]);
            return UASSET_OK;
        },
        GSection, "Unexpected object graph export edge read failure");
}

uasset_status uasset_object_graph_get_edge_reference_path(const uasset_object_graph* graph,
                                                          uint32_t edge_index, uasset_string* out,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || edge_index >= graph->snapshot.edges.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid edge index or string output", GSection);
            }
            return make_uasset_string(graph->snapshot.edges[edge_index].reference_path, out, error);
        },
        GSection, "Unexpected object graph edge path failure");
}

uasset_status uasset_object_graph_get_export_edge_reference_path(const uasset_object_graph* graph,
                                                                 uint32_t export_index,
                                                                 uint32_t ordinal,
                                                                 uasset_string* out,
                                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || export_index >= graph->snapshot.export_edge_ranges.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid export or string output", GSection);
            }
            const std::pair<std::uint32_t, std::uint32_t>& range =
                graph->snapshot.export_edge_ranges[export_index];
            if (ordinal >= range.second) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Edge ordinal is out of range", GSection);
            }
            return make_uasset_string(graph->snapshot.edges[range.first + ordinal].reference_path,
                                      out, error);
        },
        GSection, "Unexpected object graph edge path failure");
}

uasset_status uasset_object_graph_get_export_lazy_guid_annotation(const uasset_object_graph* graph,
                                                                  uint32_t export_index,
                                                                  const uint8_t** out_data,
                                                                  size_t* out_size,
                                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_graph(graph, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_data == nullptr || out_size == nullptr ||
                export_index >= graph->snapshot.exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid export index or annotation outputs", GSection);
            }
            const std::vector<std::uint8_t>& bytes =
                graph->snapshot.exports[export_index].lazy_guid_annotation;
            if (bytes.empty()) {
                *out_data = nullptr;
                *out_size = 0U;
            } else {
                *out_data = bytes.data();
                *out_size = bytes.size();
            }
            return UASSET_OK;
        },
        GSection, "Unexpected object graph lazy GUID annotation read failure");
}

void uasset_object_graph_release(uasset_object_graph* graph) {
    delete graph;
}
