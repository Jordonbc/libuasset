// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "package/package.h"

namespace libuasset {

/** First matching table position and total match count for a package lookup. */
struct PackageLookupMatch {
    /** True for a local export; false for an import. */
    bool is_export = false;
    /** Zero-based index in the selected table, or zero when absent. */
    std::uint32_t index = 0U;
    /** Total matching entries in import-then-export order. */
    std::uint32_t match_count = 0U;
};

/**
 * Validates that package import/export counts fit the supported int32 range.
 *
 * @param package Package whose export and import table sizes are checked.
 * @return True when both tables fit in a non-negative int32 count.
 * @note Paired with classify_package_index_for, whose callers must ensure both
 *       table counts fit int32 before relying on its classification.
 */
bool package_index_tables_fit_int32(const Package& package) noexcept;

/**
 * Classifies a raw package index against the package import/export tables.
 *
 * @param package Package supplying export and import table sizes; both counts
 *               must fit in a non-negative int32 (check with
 *               package_index_tables_fit_int32 when table sizes are untrusted).
 * @param raw_index Raw package index value.
 * @return Classification result; valid is false when out of range.
 */
PackageIndexClassification classify_package_index_for(const Package& package,
                                                      std::int32_t raw_index) noexcept;

/**
 * Finds the first name table entry with exact UTF-8 text.
 *
 * @param package Package whose name table is searched in table order.
 * @param name Exact UTF-8 query text.
 * @return Zero-based index of the first match, or an empty optional when absent.
 */
std::optional<std::size_t> find_name_index(const Package& package, std::string_view name);

/**
 * Looks up name table entries by exact UTF-8 text.
 *
 * @param package Package whose name table is searched in table order.
 * @param name Exact UTF-8 query text.
 * @return Match count and first matching zero-based index when present.
 */
PackageLookupMatch find_name_matches(const Package& package, std::string_view name);

/**
 * Looks up import and export objects by exact resolved object name.
 *
 * @param package Package whose imports then exports are searched in table order.
 * @param name Exact resolved UTF-8 object name.
 * @return First match and total count, or an invalid name reference error.
 */
ValueResult<PackageLookupMatch> find_object_name_matches(const Package& package,
                                                         std::string_view name);

/**
 * Looks up import and export objects by canonical object path.
 *
 * @param package Package whose imports then exports are searched in table order.
 * @param path Query path compared with ASCII case folding.
 * @return First match and total count, or an object path resolution error.
 */
ValueResult<PackageLookupMatch> find_object_path_matches(const Package& package,
                                                         std::string_view path);

} // namespace libuasset
