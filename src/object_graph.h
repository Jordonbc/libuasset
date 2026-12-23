#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "error.h"
#include "libuasset/libuasset_object_graph.h"
#include "libuasset/libuasset_object_payload.h"
#include "package.h"

namespace libuasset {

/** One import or export node inside an ObjectGraphSnapshot. */
struct ObjectGraphNodeRecord {
    /** Public node descriptor. */
    lu_object_graph_node_info info{};
    /** Exact validated lazy-object GUID marker bytes in stored byte order. */
    std::vector<std::uint8_t> lazy_guid_annotation;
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
    /** Object payload framing info per export when framing was decodable. */
    std::vector<lu_object_payload_info> export_payload_infos;
    /** Nonzero when export_payload_infos entry is valid. */
    std::vector<std::uint8_t> export_payload_info_present;
};

/**
 * Builds the object graph snapshot for a package.
 *
 * @param package Package supplying tables, payloads and versions.
 * @param duplicate_archive True when native object payloads use duplication form.
 * @return Snapshot or an Error.
 */
ValueResult<ObjectGraphSnapshot> build_object_graph(const Package& package,
                                                    bool duplicate_archive = false);

} // namespace libuasset
