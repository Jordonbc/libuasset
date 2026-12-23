#include "libuasset/libuasset_object_graph.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "object_graph.h"

/** Owned object graph snapshot handle. */
struct lu_object_graph {
    libuasset::ObjectGraphSnapshot snapshot;
};

namespace {

constexpr const char* GSection = "object-graph";

using libuasset::ObjectGraphEdgeRecord;
using libuasset::ObjectGraphNodeRecord;
using libuasset::ObjectGraphSnapshot;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

lu_status require_graph(const lu_object_graph* graph, lu_error* error) noexcept {
    if (graph == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Object graph is required", GSection);
    }
    return LU_OK;
}

const ObjectGraphNodeRecord* find_node(const ObjectGraphSnapshot& snapshot,
                                       std::int32_t package_index) noexcept {
    if (package_index == 0) {
        return nullptr;
    }
    if (package_index > 0) {
        const std::uint32_t slot = static_cast<std::uint32_t>(package_index - 1);
        return slot < snapshot.exports.size() ? &snapshot.exports[slot] : nullptr;
    }
    const std::uint32_t slot =
        static_cast<std::uint32_t>(-static_cast<std::int64_t>(package_index) - 1);
    return slot < snapshot.imports.size() ? &snapshot.imports[slot] : nullptr;
}

bool outer_ref_of(const ObjectGraphSnapshot& snapshot, std::int32_t package_index,
                  std::int32_t& out_ref) noexcept {
    const ObjectGraphNodeRecord* node = find_node(snapshot, package_index);
    if (node == nullptr) {
        return false;
    }
    out_ref = node->info.outer_ref;
    return true;
}

/** Validates optional graph build options and extracts the duplication flag. */
lu_status parse_graph_options(const lu_object_graph_build_options* options,
                              bool& out_duplicate_archive, lu_error* error) {
    out_duplicate_archive = false;
    if (options == nullptr) {
        return LU_OK;
    }
    const std::uint32_t minimum_size =
        static_cast<std::uint32_t>(sizeof(lu_object_graph_build_options));
    if (options->struct_size != 0U && options->struct_size < minimum_size) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "lu_object_graph_build_options struct_size is too small", GSection);
    }
    if (options->duplicate_archive > 1U || options->reserved[0] != 0U ||
        options->reserved[1] != 0U || options->reserved[2] != 0U) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "lu_object_graph_build_options fields are invalid", GSection);
    }
    out_duplicate_archive = options->duplicate_archive != 0U;
    return LU_OK;
}

/** Builds a graph after validating common arguments and options. */
lu_status build_graph_checked(const lu_package* package,
                              const lu_object_graph_build_options* options,
                              lu_object_graph** out_graph, lu_error* error) {
    if (package == nullptr || out_graph == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package and output graph are required", GSection);
    }
    bool duplicate_archive = false;
    const lu_status option_status = parse_graph_options(options, duplicate_archive, error);
    if (option_status != LU_OK) {
        return option_status;
    }
    ValueResult<ObjectGraphSnapshot> built =
        libuasset::build_object_graph(package->package, duplicate_archive);
    if (!built) {
        return set_error(error, built.error());
    }
    std::unique_ptr<lu_object_graph> result = std::make_unique<lu_object_graph>();
    result->snapshot = std::move(*built);
    *out_graph = result.release();
    return LU_OK;
}

} // namespace

lu_status lu_package_build_object_graph(const lu_package* package, lu_object_graph** out_graph,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return build_graph_checked(package, nullptr, out_graph, error); },
        GSection, "Unexpected object graph construction failure");
}

lu_status lu_package_build_object_graph_with_options(const lu_package* package,
                                                     const lu_object_graph_build_options* options,
                                                     lu_object_graph** out_graph, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return build_graph_checked(package, options, out_graph, error); },
        GSection, "Unexpected object graph construction failure");
}

uint32_t lu_object_graph_export_count(const lu_object_graph* graph) {
    return graph == nullptr ? 0U : static_cast<uint32_t>(graph->snapshot.exports.size());
}

uint32_t lu_object_graph_import_count(const lu_object_graph* graph) {
    return graph == nullptr ? 0U : static_cast<uint32_t>(graph->snapshot.imports.size());
}

lu_status lu_object_graph_get_export_node(const lu_object_graph* graph, uint32_t export_index,
                                          lu_object_graph_node_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || export_index >= graph->snapshot.exports.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid export node or output", GSection);
            }
            *out = graph->snapshot.exports[export_index].info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected object graph export node read failure");
}

lu_status lu_object_graph_get_export_payload_boundaries(const lu_object_graph* graph,
                                                        uint32_t export_index,
                                                        lu_object_payload_info* out_info,
                                                        uint8_t* out_found, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_info == nullptr || out_found == nullptr ||
                export_index >= graph->snapshot.exports.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid export index or boundary outputs", GSection);
            }
            const bool present =
                export_index < graph->snapshot.export_payload_info_present.size() &&
                graph->snapshot.export_payload_info_present[export_index] != 0U;
            if (present) {
                *out_info = graph->snapshot.export_payload_infos[export_index];
                out_info->struct_size = sizeof(*out_info);
                *out_found = 1U;
            } else {
                *out_info = lu_object_payload_info{};
                out_info->struct_size = sizeof(*out_info);
                *out_found = 0U;
            }
            return LU_OK;
        },
        GSection, "Unexpected object graph boundary read failure");
}

lu_status lu_object_graph_get_import_node(const lu_object_graph* graph, uint32_t import_index,
                                          lu_object_graph_node_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || import_index >= graph->snapshot.imports.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid import node or output", GSection);
            }
            *out = graph->snapshot.imports[import_index].info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected object graph import node read failure");
}

lu_status lu_object_graph_get_outer_chain(const lu_object_graph* graph, int32_t package_index,
                                          int32_t* out_links, uint32_t capacity,
                                          uint32_t* out_count, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_count == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Output count is required",
                                    GSection);
            }
            std::vector<int32_t> chain;
            if (package_index != 0) {
                if (find_node(graph->snapshot, package_index) == nullptr) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Package index is out of range", GSection);
                }
                std::vector<int32_t> visited;
                int32_t current = package_index;
                while (current != 0) {
                    if (std::find(visited.begin(), visited.end(), current) != visited.end()) {
                        return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                            "Outer chain contains a cycle", GSection);
                    }
                    visited.push_back(current);
                    chain.push_back(current);
                    std::int32_t outer = 0;
                    if (!outer_ref_of(graph->snapshot, current, outer)) {
                        return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                            "Outer chain references an unknown node", GSection);
                    }
                    current = outer;
                }
            }
            *out_count = static_cast<uint32_t>(chain.size());
            if (out_links == nullptr) {
                return LU_OK;
            }
            if (capacity < chain.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Outer chain capacity is too small", GSection);
            }
            for (std::size_t index = 0U; index < chain.size(); ++index) {
                out_links[index] = chain[index];
            }
            return LU_OK;
        },
        GSection, "Unexpected object graph outer chain lookup failure");
}

lu_status lu_object_graph_child_export_count(const lu_object_graph* graph,
                                             int32_t outer_package_index, uint32_t* out_count,
                                             lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_count == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Output count is required",
                                    GSection);
            }
            uint32_t count = 0U;
            for (const ObjectGraphNodeRecord& node : graph->snapshot.exports) {
                if (node.info.outer_ref == outer_package_index) {
                    ++count;
                }
            }
            *out_count = count;
            return LU_OK;
        },
        GSection, "Unexpected object graph child export count failure");
}

lu_status lu_object_graph_get_child_export(const lu_object_graph* graph,
                                           int32_t outer_package_index, uint32_t ordinal,
                                           uint32_t* out_export_index, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_export_index == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index output is required", GSection);
            }
            std::uint32_t seen = 0U;
            for (std::uint32_t index = 0U; index < graph->snapshot.exports.size(); ++index) {
                if (graph->snapshot.exports[index].info.outer_ref != outer_package_index) {
                    continue;
                }
                if (seen == ordinal) {
                    *out_export_index = index;
                    return LU_OK;
                }
                ++seen;
            }
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Child ordinal is out of range",
                                GSection);
        },
        GSection, "Unexpected object graph child export lookup failure");
}

lu_status lu_object_graph_find_class_default_object(const lu_object_graph* graph,
                                                    int32_t class_package_index,
                                                    uint32_t* out_export_index, uint8_t* out_found,
                                                    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_export_index == nullptr || out_found == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Outputs are required",
                                    GSection);
            }
            *out_found = 0U;
            if (class_package_index > 0) {
                const std::uint32_t class_export =
                    static_cast<std::uint32_t>(class_package_index - 1);
                if (class_export < graph->snapshot.explicit_cdo_by_export.size()) {
                    const std::uint32_t linked =
                        graph->snapshot.explicit_cdo_by_export[class_export];
                    if (linked < graph->snapshot.exports.size()) {
                        *out_export_index = linked;
                        *out_found = 1U;
                        return LU_OK;
                    }
                }
            }
            for (std::uint32_t index = 0U; index < graph->snapshot.exports.size(); ++index) {
                const lu_object_graph_node_info& info = graph->snapshot.exports[index].info;
                if (info.is_class_default_object != 0U && info.class_ref == class_package_index) {
                    *out_export_index = index;
                    *out_found = 1U;
                    return LU_OK;
                }
            }
            return LU_OK;
        },
        GSection, "Unexpected object graph default object lookup failure");
}

lu_status lu_object_graph_get_default_object_class(const lu_object_graph* graph,
                                                   uint32_t cdo_export_index,
                                                   int32_t* out_class_package_index,
                                                   uint8_t* out_found, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_class_package_index == nullptr || out_found == nullptr ||
                cdo_export_index >= graph->snapshot.exports.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid default object export or output", GSection);
            }
            *out_found = 0U;
            const lu_object_graph_node_info& info = graph->snapshot.exports[cdo_export_index].info;
            if (info.is_class_default_object != 0U) {
                *out_class_package_index = info.class_ref;
                *out_found = 1U;
            }
            return LU_OK;
        },
        GSection, "Unexpected object graph default object class read failure");
}

lu_status lu_object_graph_get_object_path(const lu_object_graph* graph, int32_t package_index,
                                          lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                                    GSection);
            }
            if (package_index == 0) {
                return make_lu_string(std::string(), out, error);
            }
            const ObjectGraphNodeRecord* node = find_node(graph->snapshot, package_index);
            if (node == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package index is out of range", GSection);
            }
            if (node->info.outer_chain_cycle != 0U) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Object outer chain is invalid or cyclic", GSection);
            }
            if (node->info.object_path_resolved == 0U) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Object path could not be resolved", GSection);
            }
            const std::string& path =
                package_index > 0
                    ? graph->snapshot.export_paths[static_cast<std::size_t>(package_index - 1)]
                    : graph->snapshot.import_paths[static_cast<std::size_t>(
                          -static_cast<std::int64_t>(package_index) - 1)];
            return make_lu_string(path, out, error);
        },
        GSection, "Unexpected object path conversion failure");
}

uint32_t lu_object_graph_edge_count(const lu_object_graph* graph) {
    return graph == nullptr ? 0U : static_cast<uint32_t>(graph->snapshot.edges.size());
}

lu_status lu_object_graph_get_edge(const lu_object_graph* graph, uint32_t edge_index,
                                   lu_object_graph_edge_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || edge_index >= graph->snapshot.edges.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid edge index or output", GSection);
            }
            *out = graph->snapshot.edges[edge_index].info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected object graph edge read failure");
}

uint32_t lu_object_graph_export_edge_count(const lu_object_graph* graph, uint32_t export_index) {
    if (graph == nullptr || export_index >= graph->snapshot.export_edge_ranges.size()) {
        return 0U;
    }
    return graph->snapshot.export_edge_ranges[export_index].second;
}

lu_status lu_object_graph_get_export_edge(const lu_object_graph* graph, uint32_t export_index,
                                          uint32_t ordinal, lu_object_graph_edge_info* out,
                                          lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || export_index >= graph->snapshot.export_edge_ranges.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid export or output",
                                    GSection);
            }
            const std::pair<std::uint32_t, std::uint32_t>& range =
                graph->snapshot.export_edge_ranges[export_index];
            if (ordinal >= range.second) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Edge ordinal is out of range", GSection);
            }
            *out = graph->snapshot.edges[range.first + ordinal].info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected object graph export edge read failure");
}

lu_status lu_object_graph_get_edge_reference_path(const lu_object_graph* graph, uint32_t edge_index,
                                                  lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || edge_index >= graph->snapshot.edges.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid edge index or string output", GSection);
            }
            return make_lu_string(graph->snapshot.edges[edge_index].reference_path, out, error);
        },
        GSection, "Unexpected object graph edge path failure");
}

lu_status lu_object_graph_get_export_edge_reference_path(const lu_object_graph* graph,
                                                         uint32_t export_index, uint32_t ordinal,
                                                         lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || export_index >= graph->snapshot.export_edge_ranges.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid export or string output", GSection);
            }
            const std::pair<std::uint32_t, std::uint32_t>& range =
                graph->snapshot.export_edge_ranges[export_index];
            if (ordinal >= range.second) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Edge ordinal is out of range", GSection);
            }
            return make_lu_string(graph->snapshot.edges[range.first + ordinal].reference_path, out,
                                  error);
        },
        GSection, "Unexpected object graph edge path failure");
}

lu_status lu_object_graph_get_export_lazy_guid_annotation(const lu_object_graph* graph,
                                                          uint32_t export_index,
                                                          const uint8_t** out_data,
                                                          size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_graph(graph, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_data == nullptr || out_size == nullptr ||
                export_index >= graph->snapshot.exports.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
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
            return LU_OK;
        },
        GSection, "Unexpected object graph lazy GUID annotation read failure");
}

void lu_object_graph_release(lu_object_graph* graph) {
    delete graph;
}
