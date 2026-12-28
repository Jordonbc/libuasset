// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include "package/package.h"
#include "package/package_tables.h"

namespace libuasset {

/**
 * Result of one outer-chain node step.
 */
struct PackageIndexWalkStep {
    /** Classification of the current raw package index. */
    PackageIndexClassification classification;
    /** Stored outer index; zero when the current node is null or has no outer. */
    std::int32_t outer = 0;
    /** True when classification is valid and names an export or import entry. */
    bool is_node = false;
};

/**
 * Classifies one raw package index and reads its stored outer index.
 *
 * @param package Package whose tables are read.
 * @param index Raw signed package index of the current node.
 * @return Classification, stored outer index and node presence; is_node is
 *         false and outer is zero when the classification is invalid or null.
 */
PackageIndexWalkStep package_index_walk_step(const Package& package,
                                             std::int32_t index) noexcept;

/**
 * Walks an outer chain starting at a raw package index and reports whether it
 * hits an out-of-range index or a cycle.
 *
 * @param package Package whose tables are walked.
 * @param start Raw signed package index of the first node.
 * @return True when the chain is invalid (out of range or cyclic); false when
 *         the walk reaches a null index or a zero outer link.
 */
bool package_outer_chain_has_problem(const Package& package, std::int32_t start);

} // namespace libuasset
