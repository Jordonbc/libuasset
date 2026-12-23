#pragma once

#include <cstdint>

#include "binary_io.h"
#include "error.h"
#include "parse_limits.h"
#include "package.h"
#include "package_section_validation.h"

namespace libuasset {

/**
 * Validates export/import object references, outer chains, and duplicate names.
 *
 * Records informational/warning diagnostics in package.diagnostics for
 * unusual but non-fatal conditions such as duplicate export names or a zero
 * class index.
 *
 * @param package Package whose object graph is validated.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_object_graph(Package& package);
/**
 * Validates export dependency counts and preload dependency references.
 *
 * @param package Package whose dependency metadata is validated.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_preload_dependencies(const Package& package);
/**
 * Validates that nonempty header section ranges stay inside the header and do
 * not overlap the summary or one another.
 *
 * Also validates decoded offset-table row spans against the corresponding
 * section/payload/tail ranges selected by scope.
 *
 * @param package Package whose loaded header section ranges are validated.
 * @param scope Selects offset-table row families with decoded ranges available.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_header_section_ranges(
    const Package& package, const OffsetTableValidationScope& scope = {});
/**
 * Validates export payload ranges, script offsets, header/bulk boundaries, and
 * non-overlap within the package data region.
 *
 * @param package Package whose export ranges are validated.
 * @param file_size Total package buffer size.
 * @return Empty Status when valid, or malformed_structure Error.
 */
Status validate_export_ranges(const Package& package, std::uint64_t file_size);
/**
 * Loads the preload dependency export/import index array from the header.
 *
 * Clears the list when the summary count is non-positive. Bounds the count by
 * limits.max_section_entries and validates each package index.
 *
 * @param package Package receiving preload_dependencies and preload_range.
 * @param reader Reader positioned over the package buffer.
 * @param header_limit End of the header region.
 * @param limits Parsing limits.
 * @return Empty Status on success or malformed_structure Error.
 */
Status load_preload_dependencies(Package& package, BinaryReader& reader,
                                 std::uint64_t header_limit, const ParseLimits& limits);
/**
 * Runs bounded semantic validation over serialized export property streams.
 *
 * Reports duplicate map keys, duplicate set elements, duplicate property-tag
 * GUIDs and duplicate non-zero lazy-object GUID annotations as warning
 * diagnostics without modifying or rejecting the package. Unsupported or
 * unparsable script streams are skipped; malformed known property values are
 * reported as warnings while raw bytes remain preserved. Validation is bounded
 * (scripts over 256 KiB and per-stream value decoding over 256 tags / 64 KiB
 * are skipped for value checks) so package open remains fast on hostile or
 * very large property streams.
 *
 * @param package Package whose export script streams are inspected.
 * @param limits Parsing limits applied to semantic scans; a package-wide budget
 *               also bounds total scanned scripts, tags and decoded value bytes.
 * @return Empty Status; findings are recorded in package.diagnostics.
 */
Status validate_semantic_property_constraints(Package& package,
                                              const ParseLimits& limits = ParseLimits{});

} // namespace libuasset
