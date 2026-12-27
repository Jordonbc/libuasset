// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <string>
#include <vector>

#include "package/package.h"

namespace libuasset {

/**
 * Ordered hard and soft external dependency name lists.
 *
 * Names are deduplicated across both lists ignoring ASCII case, preserving
 * first-seen category order and skipping empty names.
 */
struct PackageDependencyNames {
    /** Hard dependency package names. */
    std::vector<std::string> hard;
    /** Soft dependency package names. */
    std::vector<std::string> soft;
};

/**
 * Projects aggregated dependency sets into ordered hard and soft name lists.
 *
 * @param set Aggregated dependency sets to project.
 * @return Deduplicated hard and soft names in source ordering.
 */
PackageDependencyNames project_package_dependency_names(const PackageDependencySet& set);

} // namespace libuasset
