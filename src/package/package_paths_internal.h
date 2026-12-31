// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_object_view.h"

namespace libuasset {

/** Shared bound for package object/import outer chain traversal. */
inline constexpr std::size_t GPackageObjectPathMaxDepth = 1024U;

/** Structured decomposition of one package-index object path. */
struct ObjectPathDerivation {
    /** Package segment; may be empty for a null reference or malformed chain. */
    std::string package_segment;
    /** Object path components ordered root to leaf. */
    std::vector<std::string> components;
    /** Fully formatted canonical object path. */
    std::string object_path;
    /** False when the outer chain needed a table that the view did not load. */
    bool available = true;
};

/**
 * Derives package segment, components and canonical object path for one raw index.
 *
 * Shared by resolve_object_path and class ancestry import resolution. Null
 * references return an empty derivation. Malformed, cyclic, too-deep or
 * out-of-range chains return a structured malformed_structure error. Chains
 * reaching a table with exports_available/imports_available false stop and
 * report available=false instead of fabricating entries.
 *
 * @param view Object table view whose tables are used.
 * @param package_index Raw package index.
 * @param package_path_hint Optional owning package segment fallback.
 * @return Derived path or structured error.
 */
ValueResult<ObjectPathDerivation> derive_object_path(const PackageObjectView& view,
                                                     std::int32_t package_index,
                                                     std::string_view package_path_hint);

/**
 * Derives one object path over a full package view.
 *
 * @param package Package whose tables are used.
 * @param package_index Raw package index.
 * @param package_path_hint Optional owning package segment fallback.
 * @return Derived path or structured error.
 */
ValueResult<ObjectPathDerivation> derive_object_path(const Package& package,
                                                     std::int32_t package_index,
                                                     std::string_view package_path_hint);

/**
 * Resolves one FName reference against a view's name table.
 *
 * @param view View supplying the name table.
 * @param reference FName reference to resolve.
 * @return Resolved UTF-8 text or malformed_structure Error on bad index.
 */
ValueResult<std::string> resolve_name_ref(const PackageObjectView& view, const NameRef& reference);

/**
 * Resolves a package index to a dotted/colon object path using a view.
 *
 * @param view Object table view whose tables are used.
 * @param package_index Raw package index.
 * @param package_path_hint Optional package path prefix.
 * @return Resolved object path or structured Error.
 */
ValueResult<std::string> resolve_object_path(const PackageObjectView& view,
                                             std::int32_t package_index,
                                             std::string_view package_path_hint = {});

/**
 * Resolves one local export to its canonical object path using a view.
 *
 * @param view Object table view whose tables are used.
 * @param export_index Zero-based export table index.
 * @return Canonical path or structured Error.
 */
ValueResult<std::string> resolve_export_object_path(const PackageObjectView& view,
                                                    std::uint32_t export_index);

} // namespace libuasset
