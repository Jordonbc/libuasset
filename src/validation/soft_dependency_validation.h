#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include <libuasset/advanced/validation/dependency_validation.h>

namespace libuasset {

/** One semantic finding for soft package/path dependency validation. */
struct SoftDependencyFinding {
    /** Public finding kind. */
    uasset_soft_dependency_finding_kind kind = UASSET_SOFT_DEPENDENCY_EMPTY_DECLARATION;
    /** Public source bitmask. */
    std::uint32_t source_flags = 0U;
    /** Original reference/path index or unresolved-target ordinal. */
    std::uint32_t entry_index = 0U;
    /** Canonical package name when one is available. */
    std::string package_name;
    /** Concise technical explanation. */
    std::string detail;
};

/**
 * Collects soft package reference and soft object path dependency findings.
 *
 * Missing external targets are returned as semantic findings without
 * attempting external package resolution. Existing hard/soft dependency
 * classes remain distinct. Returns an error only for malformed internal name
 * references or import outer chains.
 *
 * @param package Parsed package to inspect.
 * @return Finding list in deterministic source/target order, or Error.
 */
ValueResult<std::vector<SoftDependencyFinding>>
collect_soft_dependency_findings(const Package& package);

} // namespace libuasset
