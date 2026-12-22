#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "error.h"
#include "libuasset/libuasset_object_graph.h"
#include "package.h"

namespace libuasset {

/** One import or export node inside an ObjectGraphSnapshot. */
struct ObjectGraphNodeRecord {
    /** Public node descriptor. */
    lu_object_graph_node_info info{};
};

/** One serialized reference edge inside an ObjectGraphSnapshot. */
struct ObjectGraphEdgeRecord {
    /** Public edge descriptor. */
    lu_object_graph_edge_info info{};
    /** Decoded target reference text, including legacy soft path text. */
    std::string reference_path;
};

/** Owned graph snapshot backing the public C ABI. */
struct ObjectGraphSnapshot {
    /** Export nodes in export index order. */
    std::vector<ObjectGraphNodeRecord> exports;
    /** Import nodes in import index order. */
    std::vector<ObjectGraphNodeRecord> imports;
    /** Serialized reference edges in source export order. */
    std::vector<ObjectGraphEdgeRecord> edges;
    /** Per-export [start, count) range into edges. */
    std::vector<std::pair<std::uint32_t, std::uint32_t>> export_edge_ranges;
    /** Explicit class export -> local CDO export index, or UINT32_MAX when absent. */
    std::vector<std::uint32_t> explicit_cdo_by_export;
    /** Best-effort precomputed object path per export/import node. */
    std::vector<std::string> export_paths;
    /** Best-effort precomputed object path per import node. */
    std::vector<std::string> import_paths;
};

/**
 * Builds the object graph snapshot for a package.
 *
 * @param package Package supplying tables, payloads and versions.
 * @return Snapshot or an Error.
 */
ValueResult<ObjectGraphSnapshot> build_object_graph(const Package& package);

} // namespace libuasset
