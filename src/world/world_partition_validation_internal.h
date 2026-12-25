#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/advanced/world/world_partition_registry.h>
#include <libuasset/libuasset.h>

namespace libuasset::c_api_detail {

/** One decoded actor descriptor observed while scanning package metadata. */
struct ActorDescriptorRecord {
    /** Registry match metadata identifying the descriptor object. */
    lu_actor_registry_match_info match_info{};
    /** Decoded descriptor field summary. */
    lu_wp_actor_descriptor_info info{};
    /** Stored DataLayers FName references when requested by the scan. */
    std::vector<lu_name_ref> data_layers;
};

/** Aggregate outcome of scanning package-local actor registry descriptors. */
struct ActorDescriptorScan {
    /** Number of registry matches discovered in the package. */
    std::uint32_t match_count = 0U;
    /** Number of matches skipped because metadata or gate streams were incomplete. */
    std::uint32_t skipped_count = 0U;
    /** Successfully decoded descriptors in deterministic match order. */
    std::vector<ActorDescriptorRecord> decoded;
};

/**
 * Extracts the package component before an object separator '.' or ':'.
 *
 * @param path Object, soft-object or package path text.
 * @return The leading package component, or the full path when no separator exists.
 */
std::string package_component_from_path(std::string_view path);

/**
 * Returns whether all descriptor-required gate streams are present.
 *
 * @param versions Explicit gate version structure to inspect.
 * @return True when fortnite main/season, UE5 release and UE5 main are all present.
 */
bool has_descriptor_gate_streams(const lu_world_partition_versions& versions) noexcept;

/**
 * Resolves one package-local FName reference to owned UTF-8 text.
 *
 * @param package Package supplying the name table.
 * @param name FName reference to resolve.
 * @param out Receives resolved text on success; unchanged on failure.
 * @param error Optional error output.
 * @return LU_OK, or the name-resolution failure status.
 */
lu_status resolve_name_text(const lu_package* package, lu_name_ref name, std::string& out,
                            lu_error* error);

/**
 * Returns true when a class reference resolves to the exact class or derives locally from it.
 *
 * When graph is non-null, walk SuperIndex links through the object graph;
 * otherwise walk the package export table directly.
 *
 * @param package Package owning the class reference.
 * @param graph Optional object graph for SuperIndex traversal.
 * @param class_ref Stored class reference to resolve.
 * @param base_path Expected base class path.
 * @return True when the class chain contains base_path.
 */
bool class_ref_is_or_derives(const lu_package* package, const lu_object_graph* graph,
                             std::int32_t class_ref, const char* base_path);

/**
 * Returns true when an export's class is or derives locally from base_path.
 *
 * @param package Package owning the export.
 * @param graph Optional object graph for SuperIndex traversal.
 * @param export_index Export whose class chain is inspected.
 * @param base_path Expected base class path.
 * @return True when the export class chain contains base_path.
 */
bool export_class_is_or_derives(const lu_package* package, const lu_object_graph* graph,
                                std::uint32_t export_index, const char* base_path);

/**
 * Discovers package-local actor metadata descriptors and decodes those with complete gates.
 *
 * @param package Package whose actor registry metadata is scanned.
 * @param versions Explicit gate versions, or null to resolve gates from each descriptor.
 * @param collect_data_layer_names When true, capture each descriptor's DataLayers FName list.
 * @param out Receives match, skip and decoded descriptor records.
 * @param error Optional error output.
 * @return LU_OK, or the first discovery/metadata/decode failure.
 */
lu_status scan_package_actor_descriptors(const lu_package* package,
                                         const lu_world_partition_versions* versions,
                                         bool collect_data_layer_names, ActorDescriptorScan& out,
                                         lu_error* error);

} // namespace libuasset::c_api_detail
