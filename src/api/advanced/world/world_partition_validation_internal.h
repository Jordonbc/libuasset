// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/advanced/world/world_partition_registry.h>
#include <libuasset/libuasset.h>

#include "world/world_partition_versions.h"

namespace libuasset::c_api_detail {

/**
 * Translates the public gate-version struct into the private record.
 *
 * @param versions Public ABI gate-version record.
 * @return Equivalent private gate-version record.
 */
libuasset::WorldPartitionVersions
translate_world_partition_versions(const uasset_world_partition_versions& versions) noexcept;

/**
 * Translates a private gate-version record into the public ABI struct.
 *
 * @param versions Private gate-version record.
 * @return Equivalent public gate-version struct.
 */
uasset_world_partition_versions
to_public_world_partition_versions(const libuasset::WorldPartitionVersions& versions) noexcept;

/**
 * Resolves one package-local FName reference to owned UTF-8 text.
 *
 * @param package Package supplying the name table.
 * @param name FName reference to resolve.
 * @param out Receives resolved text on success; unchanged on failure.
 * @param error Optional error output.
 * @return UASSET_OK, or the name-resolution failure status.
 */
uasset_status resolve_name_text(const uasset_package* package, uasset_name_ref name,
                                std::string& out, uasset_error* error);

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
bool class_ref_is_or_derives(const uasset_package* package, const uasset_object_graph* graph,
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
bool export_class_is_or_derives(const uasset_package* package, const uasset_object_graph* graph,
                                std::uint32_t export_index, const char* base_path);

} // namespace libuasset::c_api_detail
