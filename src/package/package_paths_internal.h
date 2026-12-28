// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"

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
};

/**
 * Derives package segment, components and canonical object path for one raw index.
 *
 * Shared by resolve_object_path and class ancestry import resolution. Null
 * references return an empty derivation. Malformed, cyclic, too-deep or
 * out-of-range chains return a structured malformed_structure error.
 *
 * @param package Package whose tables are used.
 * @param package_index Raw package index.
 * @param package_path_hint Optional owning package segment fallback.
 * @return Derived path or structured error.
 */
ValueResult<ObjectPathDerivation> derive_object_path(const Package& package,
                                                     std::int32_t package_index,
                                                     std::string_view package_path_hint);

} // namespace libuasset
