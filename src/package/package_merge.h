// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/** One conflict or audit-recorded automatic resolution from Specifications/26. */
struct MergeConflict {
    /** Conflict category from specification 26 section 4. */
    std::string category;
    /** Canonical object path. */
    std::string object_path;
    /** Property path/container context when known. */
    std::string property_path;
    /** Base value or opaque descriptor. */
    std::string base_value;
    /** Ours value or opaque descriptor. */
    std::string ours_value;
    /** Theirs value or opaque descriptor. */
    std::string theirs_value;
    /** True when an automatic rule resolved this difference. */
    bool auto_resolved = false;
    /** Applied resolution when auto_resolved is true. */
    std::string resolution;
};

/** Result of a three-way package merge. */
struct MergeResult {
    /** True when a validated merged package was produced. */
    bool output_produced = false;
    /** Merged serialized package bytes when output_produced is true. */
    std::vector<std::uint8_t> output_bytes;
    /** Unresolved conflicts preventing output. */
    std::vector<MergeConflict> conflicts;
    /** Automatic resolutions included for audit. */
    std::vector<MergeConflict> auto_resolved;
    /** True when editor metadata/registry sections were preserved stale. */
    bool metadata_stale = false;
    /** Short explanation of the merge outcome. */
    std::string summary;
};

/**
 * Merges two divergent derivatives of one common base package.
 *
 * Unsupported/cooked/unversioned inputs and mismatched package identity are
 * rejected. The merge uses the semantic comparison model to classify changes
 * and reconstructs a validated package only when all differences are
 * fast-forward, identical, or disjoint tagged-property changes on a common
 * object graph. All other differences are reported as conflicts with no output.
 * No destination file is written and no external packages are loaded.
 *
 * @param base Common base package.
 * @param ours First derivative.
 * @param theirs Second derivative.
 * @return Merge result with conflicts or validated output bytes, or an Error
 *         for rejected/invalid inputs.
 */
ValueResult<MergeResult> merge_packages(const Package& base, const Package& ours,
                                        const Package& theirs);

} // namespace libuasset
