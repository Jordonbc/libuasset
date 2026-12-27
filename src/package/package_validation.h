// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_section_validation.h"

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
 * Validates append-only loaded import/export mutations against a candidate
 * summary and object graph without mutating or publishing output.
 *
 * The existing entry order and bytes are preserved; the appended entries are
 * checked for valid names, index bounds, acyclic outer chains and dependency
 * count consistency. Unsafe loaded layouts (offset tables, trailers, opaque
 * tails or relocated sections) are rejected with structured diagnostics.
 *
 * @param package Loaded package being mutated.
 * @param added_imports Number of imports to append (0 or 1).
 * @param added_exports Number of exports to append (0 or 1).
 * @return Empty Status when the append is structurally safe, or a structured error.
 */
Status validate_loaded_append(const Package& package, std::size_t added_imports,
                              std::size_t added_exports);
/**
 * Validates every FName reference carried by one import entry.
 *
 * @param names Name table to validate against.
 * @param entry Import entry whose class/object/package names are checked.
 * @param limits Parsing limits.
 * @return Empty Status or the first name-table error.
 */
Status validate_import_entry_names(const NameTable& names, const ImportEntry& entry,
                                   const ParseLimits& limits);
/**
 * Raises the loaded export-data name boundary to NameCount when an appended
 * or reused name index falls at or above the current boundary.
 *
 * Leaves programmatic packages unchanged and marks a loaded package modified
 * only when the boundary must move.
 *
 * @param package Package whose summary boundary is updated.
 * @param name_index Name index being referenced by export data.
 */
void raise_loaded_name_boundary(Package& package, std::uint32_t name_index);
/**
 * Raises the loaded export-data name boundary to NameCount for edits whose
 * replacement export payload bytes may reference arbitrary name indices.
 *
 * @param package Package whose summary boundary is updated.
 */
void raise_loaded_name_boundary_to_end(Package& package);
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
Status validate_header_section_ranges(const Package& package,
                                      const OffsetTableValidationScope& scope = {});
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
Status load_preload_dependencies(Package& package, BinaryReader& reader, std::uint64_t header_limit,
                                 const ParseLimits& limits);
/**
 * Runs bounded semantic validation over serialized export property streams.
 *
 * Detects duplicate map keys, duplicate set elements, duplicate serialized
 * property slots (property Name + effective ArrayIndex within one export),
 * schema-conflicting property-tag GUID mappings, duplicate non-zero lazy-object
 * GUID annotations and malformed known property values without modifying or
 * rejecting the package in lenient mode. Property GUID conflict detection is
 * schema-scoped through an authoritative PropertyGuids map when present: a GUID
 * shared by current and historically renamed property names is allowed when it
 * resolves to one schema field, and repeated CDO/instance or static-array slots
 * are allowed. Without authoritative schema evidence, different stored names
 * sharing a GUID are not treated as a proven collision. Lenient mode publishes
 * warning diagnostics in package.diagnostics, strict mode returns the first
 * anomaly as a structured error with no_output guaranteed, and suppress-warnings
 * mode retains findings in package.suppressed_diagnostics for later reports
 * while hiding them from public package diagnostics. Unsupported or unparsable
 * script streams are skipped while raw bytes remain preserved. Validation is
 * bounded (scripts over 256 KiB and per-stream value decoding over 256 tags /
 * 64 KiB are skipped for value checks) so package open remains fast on hostile
 * or very large property streams.
 *
 * @param package Package whose export script streams are inspected.
 * @param limits Parsing limits applied to semantic scans; a package-wide budget
 *               also bounds total scanned scripts, tags and decoded value bytes.
 * @param mode Validation policy controlling warning publication or escalation.
 * @return Empty Status in lenient/suppress modes (lenient findings recorded in
 *         package.diagnostics, suppress findings retained internally), or
 *         malformed_property Error in strict mode.
 */
Status validate_semantic_property_constraints(Package& package,
                                              const ParseLimits& limits = ParseLimits{},
                                              ValidationMode mode = ValidationMode::lenient);

/**
 * Applies strict-mode DataResourceOffset enforcement from Specifications/27
 * section 2 step 7.
 *
 * Lenient and suppress-warnings loading preserve the documented compatibility
 * exception that treats DataResourceOffset 0 as an absent table; positive
 * values remain rejected by the baseline summary validator. In strict mode any
 * non-negative DataResourceOffset indicates cooked-only data resources and is
 * rejected as unsupported_cooked with structured path, section, limit, offset
 * when the summary end offset is known, and no_output=true.
 *
 * @param summary Parsed package summary to inspect.
 * @return Empty Status when DataResourceOffset is negative, or
 *         unsupported_cooked Error for a non-negative offset.
 */
Status validate_strict_data_resource_offset(const PackageSummary& summary);

} // namespace libuasset
