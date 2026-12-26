#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/objects/object_payload.h>

namespace libuasset {

/** One import or export node inside an ObjectGraphSnapshot. */
struct ObjectGraphNodeRecord {
    /** Public node descriptor. */
    uasset_object_graph_node_info info{};
    /** Exact validated lazy-object GUID marker bytes in stored byte order. */
    std::vector<std::uint8_t> lazy_guid_annotation;
};

/** One serialized reference edge inside an ObjectGraphSnapshot. */
struct ObjectGraphEdgeRecord {
    /** Public edge descriptor. */
    uasset_object_graph_edge_info info{};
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
    std::vector<uasset_object_payload_info> export_payload_infos;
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

/**
 * Locates a graph node by signed package index.
 *
 * @param snapshot Graph supplying export and import nodes.
 * @param package_index Signed package index; zero addresses null.
 * @return Node record or null when the index addresses no node.
 */
const ObjectGraphNodeRecord* find_object_graph_node(const ObjectGraphSnapshot& snapshot,
                                                    std::int32_t package_index) noexcept;

/**
 * Walks the circular-safe outer chain starting at package_index itself.
 *
 * @param snapshot Graph supplying nodes and outer references.
 * @param package_index Signed package index of the starting node.
 * @return Package indices from package_index to the last nonzero link, or an
 * Error when the index is unknown, the chain cycles or it hits an unknown node.
 */
ValueResult<std::vector<std::int32_t>> resolve_outer_chain(const ObjectGraphSnapshot& snapshot,
                                                           std::int32_t package_index);

/**
 * Counts exports whose stored outer_ref equals outer_package_index.
 *
 * @param snapshot Graph supplying export nodes.
 * @param outer_package_index Signed package index of the outer node.
 * @return Number of matching exports.
 */
std::uint32_t count_child_exports(const ObjectGraphSnapshot& snapshot,
                                  std::int32_t outer_package_index) noexcept;

/**
 * Finds the ordinal-th export index owned by outer_package_index.
 *
 * @param snapshot Graph supplying export nodes.
 * @param outer_package_index Signed package index of the outer node.
 * @param ordinal Zero-based match ordinal in export table order.
 * @return Export table index, or invalid_argument Error when out of range.
 */
ValueResult<std::uint32_t> find_child_export(const ObjectGraphSnapshot& snapshot,
                                             std::int32_t outer_package_index,
                                             std::uint32_t ordinal);

/**
 * Finds the first local class default object export for a class reference.
 *
 * @param snapshot Graph supplying nodes and explicit CDO links.
 * @param class_package_index Signed package index of the class.
 * @return Export table index, or UINT32_MAX when no local CDO matches.
 */
std::uint32_t find_class_default_object(const ObjectGraphSnapshot& snapshot,
                                        std::int32_t class_package_index) noexcept;

/**
 * Reads the stored class reference of an export without applying CDO flags.
 *
 * @param snapshot Graph supplying export nodes.
 * @param cdo_export_index Export table index of the default object.
 * @return Class package index, or an invalid_argument Error when the export
 * index is out of range.
 */
ValueResult<std::int32_t> default_object_class(const ObjectGraphSnapshot& snapshot,
                                               std::uint32_t cdo_export_index);

/**
 * Reads the precomputed canonical object path of a package index.
 *
 * @param snapshot Graph supplying precomputed paths and node flags.
 * @param package_index Signed package index of the target node.
 * @return Object path text (empty for zero), or an Error when the index is
 * unknown, its outer chain is cyclic or its path was not resolved.
 */
ValueResult<std::string> object_path_for(const ObjectGraphSnapshot& snapshot,
                                         std::int32_t package_index);

} // namespace libuasset
