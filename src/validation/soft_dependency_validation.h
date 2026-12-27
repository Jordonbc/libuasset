// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/** Private finding kind classification matching public enum values. */
enum class SoftDependencyFindingKind : std::uint32_t {
    /** Empty/None entry in the soft package reference list. */
    empty_declaration = 1U,
    /** Duplicate package name in the soft package reference list. */
    duplicate_declaration = 2U,
    /** Soft declaration or soft object path targets the current package itself. */
    self_reference = 3U,
    /** Non-null soft object path has no collectable non-None package part. */
    path_without_package = 4U,
    /** Soft path package is absent from the soft package reference declarations. */
    undeclared_path_package = 5U,
    /** External soft target package is unresolved from this package alone. */
    unresolved_target = 6U,
};

/** Source bits attached to soft dependency findings matching public flag values. */
namespace soft_dependency_source {
/** Target is declared in the soft package reference list. */
inline constexpr std::uint32_t kDeclaration = 1U << 0;
/** Target was extracted from a soft object path table entry. */
inline constexpr std::uint32_t kSoftPath = 1U << 1;
/** Target package is also present in the distinct hard dependency class. */
inline constexpr std::uint32_t kHardImport = 1U << 2;
} // namespace soft_dependency_source

/** One private semantic finding for soft package/path dependency validation. */
struct SoftDependencyFinding {
    /** Private finding kind. */
    SoftDependencyFindingKind kind = SoftDependencyFindingKind::empty_declaration;
    /** Source bitmask of soft_dependency_source flags. */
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
