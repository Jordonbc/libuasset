// SPDX-License-Identifier: MPL-2.0

#include "package/package_index_walk.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "package/package_lookup.h"

namespace libuasset {
namespace {

/** Reads the stored outer index of an export or import classification. */
std::int32_t package_index_outer(const Package& package,
                                 const PackageIndexClassification& classification) noexcept {
    if (classification.kind == PackageIndexKind::local_export) {
        return package.exports.entries()[static_cast<std::size_t>(classification.resolved_index)]
            .outer_index;
    }
    return package.imports.entries()[static_cast<std::size_t>(classification.resolved_index)]
        .outer_index;
}

} // namespace

PackageIndexWalkStep package_index_walk_step(const Package& package,
                                             std::int32_t index) noexcept {
    PackageIndexWalkStep step;
    step.classification = classify_package_index_for(package, index);
    step.is_node = step.classification.valid &&
                   step.classification.kind != PackageIndexKind::null_reference;
    if (step.is_node) {
        step.outer = package_index_outer(package, step.classification);
    }
    return step;
}

bool package_outer_chain_has_problem(const Package& package, std::int32_t start) {
    if (start == 0) {
        return false;
    }
    std::vector<std::uint32_t> visited;
    std::int32_t current = start;
    while (current != 0) {
        const PackageIndexWalkStep step = package_index_walk_step(package, current);
        if (!step.classification.valid) {
            return true;
        }
        if (!step.is_node) {
            return false;
        }
        const std::uint32_t node_id =
            step.classification.kind == PackageIndexKind::local_export
                ? static_cast<std::uint32_t>(step.classification.resolved_index)
                : static_cast<std::uint32_t>(package.export_count() +
                                             step.classification.resolved_index);
        if (std::find(visited.begin(), visited.end(), node_id) != visited.end()) {
            return true;
        }
        visited.push_back(node_id);
        current = step.outer;
    }
    return false;
}

} // namespace libuasset
