#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "package/package.h"
#include <libuasset/advanced/world/world_partition_descriptor.h>

namespace libuasset {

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
 * @param versions Explicit gate structure to inspect.
 * @return True when fortnite main/season, UE5 release and UE5 main are all present.
 */
bool has_descriptor_gate_streams(const uasset_world_partition_versions& versions) noexcept;

/** Returns the next super reference for one package index during a class chain walk. */
using ClassSuperResolver =
    std::function<std::optional<std::int32_t>(std::int32_t current_package_index)>;

/**
 * Returns true when a class reference resolves to the exact class or derives locally from it.
 *
 * @param package Package owning the class reference.
 * @param class_ref Stored class reference to resolve.
 * @param base_path Expected base class path.
 * @param next_super Resolves the super reference for each class package index.
 * @return True when the class chain contains base_path.
 */
bool class_ref_is_or_derives(const Package& package, std::int32_t class_ref,
                             std::string_view base_path,
                             const ClassSuperResolver& next_super);

/**
 * Returns true when an export's class is or derives locally from base_path.
 *
 * @param package Package owning the export.
 * @param export_index Export whose class chain is inspected.
 * @param base_path Expected base class path.
 * @param next_super Resolves the super reference for each class package index.
 * @return True when the export class chain contains base_path.
 */
bool export_class_is_or_derives(const Package& package, std::uint32_t export_index,
                                std::string_view base_path,
                                const ClassSuperResolver& next_super);

} // namespace libuasset
