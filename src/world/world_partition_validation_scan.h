// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "world/world_partition_actor_descriptor.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_versions.h"

namespace libuasset {

/** One decoded actor descriptor observed while scanning package metadata. */
struct ActorDescriptorRecord {
    /** Package-local registry object index identifying the descriptor. */
    std::uint32_t object_index = 0U;
    /** Decoded descriptor field summary. */
    WpActorDescriptorInfo info;
    /** Stored DataLayers FName references when requested by the scan. */
    std::vector<NameRef> data_layers;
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
 * Resolves stored ActorMetaData custom-version entries into World Partition gates.
 *
 * Maps only documented GUID keys. Duplicate keys are rejected: the affected
 * stream is cleared and false is returned instead of taking the last duplicate.
 *
 * @param versions Stored custom-version entries in wire order.
 * @param out_versions Receives the resolved gate-version record.
 * @return True when no duplicate key was present, false otherwise.
 */
bool resolve_actor_metadata_wp_versions(const std::vector<ActorMetaDataVersion>& versions,
                                        WorldPartitionVersions& out_versions) noexcept;

/**
 * Resolves package summary custom-version entries into World Partition gates.
 *
 * Uses the same documented GUID-key mapping and duplicate rejection as
 * resolve_actor_metadata_wp_versions.
 *
 * @param package Package whose summary custom versions are inspected.
 * @param out_versions Receives the resolved gate-version record.
 * @return True when no duplicate key was present, false otherwise.
 */
bool resolve_package_wp_versions(const Package& package,
                                 WorldPartitionVersions& out_versions) noexcept;

/**
 * Discovers package-local actor metadata descriptors and decodes those with complete gates.
 *
 * @param package Package whose actor registry metadata is scanned.
 * @param versions Explicit gate versions, or null to resolve gates from each descriptor.
 * @param collect_data_layer_names When true, capture each descriptor's DataLayers FName list.
 * @param out Receives match, skip and decoded descriptor records.
 * @return Empty Status on success, or the first discovery/metadata/decode failure.
 */
Status scan_package_actor_descriptors(const Package& package,
                                      const WorldPartitionVersions* versions,
                                      bool collect_data_layer_names, ActorDescriptorScan& out);

} // namespace libuasset
