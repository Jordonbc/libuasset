// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/**
 * Index translation tables for one table compaction/removal operation.
 *
 * Each entry maps an old zero-based index to its new index, or -1 when the old
 * entry was removed. Name, soft-path and package references are only rewritten
 * where this typed scan fully covers their containing region.
 */
struct PackageReferenceMaps {
    /** Old name index to new name index, or -1 when removed. */
    std::vector<std::int32_t> names;
    /** Old import index to new import index, or -1 when removed. */
    std::vector<std::int32_t> imports;
    /** Old export index to new export index, or -1 when removed. */
    std::vector<std::int32_t> exports;
    /** Old soft-object-path index to new index, or -1 when removed. */
    std::vector<std::int32_t> soft_paths;
    /** True when any table mapping removes an entry. */
    bool has_removals = false;
};

/** Creates identity maps for a package with the supplied table sizes. */
PackageReferenceMaps make_identity_reference_maps(const Package& package);

/** True when every map entry maps i to i. */
bool reference_maps_are_identity(const PackageReferenceMaps& maps) noexcept;

/** True when no name mapping changes. */
bool reference_name_maps_identity(const PackageReferenceMaps& maps) noexcept;
/** True when no package-index mapping changes. */
bool reference_package_maps_identity(const PackageReferenceMaps& maps) noexcept;
/** True when no soft-path mapping changes. */
bool reference_soft_path_maps_identity(const PackageReferenceMaps& maps) noexcept;

/** Summary of typed reference coverage across package sections and payloads. */
struct PackageReferenceCoverage {
    /** True when every export payload was completely decoded as known typed data. */
    bool payloads_fully_covered = false;
    /** True when every export payload was inspected (decoded or empty). */
    bool payloads_covered = false;
    /** Number of export payloads that could not be fully decoded. */
    std::size_t undecoded_payload_count = 0U;
    /** Export indices whose payloads are not completely typed/decoded. */
    std::vector<std::uint32_t> undecoded_exports;
    /** Count of deduplicated per-export hard package-index references in decoded payloads. */
    std::size_t hard_reference_count = 0U;
    /** Number of decoded name references in payloads. */
    std::size_t name_reference_count = 0U;
    /** Number of decoded soft-object-path values in payloads. */
    std::size_t soft_path_reference_count = 0U;
    /** Local export indices targeted by decoded lazy object references. */
    std::vector<std::uint32_t> lazy_reference_targets;
};

/**
 * Scans all typed reference sites of a package and reports payload coverage.
 *
 * Header model tables, metadata, registry, searchable names, import type
 * hierarchies and soft references are always typed. Export payloads must parse
 * as complete ordinary object frames with fully decodable property values to
 * be considered covered; opaque or unsupported payloads are reported and block
 * remapping.
 *
 * @param package Package to inspect.
 * @return Coverage summary or a structural error while scanning.
 */
ValueResult<PackageReferenceCoverage> scan_package_reference_coverage(const Package& package);

/**
 * Remaps all typed references of a package in place using the supplied maps.
 *
 * The package header model is updated first, then each export payload is
 * decoded under the supplied old-package context and rewritten under the
 * updated package context. Uncovered/opaque payloads cause a preservation error
 * with no partially remapped package state (the caller operates on a staged
 * candidate). Name and soft-path transitions between indexed and inline forms
 * are supported for complete ordinary frames.
 *
 * @param old_package Package model used to decode original payload indices.
 * @param package Candidate package whose header has already been updated.
 * @param maps Index translation tables derived from old table inventories.
 * @return Empty Status or a preservation/malformed error.
 */
Status remap_package_references(const Package& old_package, Package& package,
                                const PackageReferenceMaps& maps);

/**
 * Remaps references using explicit old-row provenance for each current export
 * row (-1 marks a newly appended row with no old payload context).
 *
 * The transaction layer uses this overload across multiple batched edits where
 * a row's original source index differs from its immediately preceding index.
 *
 * @param old_package Package context used to decode old payloads.
 * @param package Candidate package with new header tables and old row fields.
 * @param maps Index translation tables.
 * @param old_row_indices Old process row per new export row, -1 when appended.
 * @return Empty Status or preservation/malformed error.
 */
Status remap_package_references_with_rows(const Package& old_package, Package& package,
                                          const PackageReferenceMaps& maps,
                                          std::span<const std::int64_t> old_row_indices);

/**
 * Rewrites only one export payload with typed reference maps.
 *
 * Used by export duplication to retarget references from the source export to
 * its duplicate without changing any other payload or the package header.
 *
 * @param old_package Package context used to decode old payload indices.
 * @param package Candidate package with final name/soft-path tables.
 * @param old_entry Original export entry used for script framing.
 * @param payload Original payload bytes.
 * @param maps Reference translation maps.
 * @param out_script_end Receives the rewritten script extent.
 * @param out_bytes Receives the rewritten payload bytes.
 * @return Empty Status or preservation/malformed error.
 */
Status rewrite_export_payload_references(const Package& old_package, const Package& package,
                                         const ExportEntry& old_entry,
                                         std::span<const std::uint8_t> payload,
                                         const PackageReferenceMaps& maps,
                                         std::uint64_t& out_script_end,
                                         std::vector<std::uint8_t>& out_bytes);

/**
 * Refreshes one export's DependsMap row from typed references in its payload.
 *
 * The row is rebuilt as a deterministic deduplicated list of hard object
 * references encountered in decoded payload property values (excluding soft
 * paths and native external dependencies), matching the harvested-data model
 * of Specifications/09-Dependencies.md section 3.2.
 *
 * @param package Package whose export payload is inspected.
 * @param export_index Export row to refresh.
 * @return Empty Status, or a preservation error when the payload is not fully
 *         decoded typed data.
 */
Status refresh_export_dependency_row(Package& package, std::uint32_t export_index);

/**
 * Refreshes all DependsMap rows from typed payload references.
 *
 * @param package Package whose rows are rebuilt.
 * @return Empty Status or a preservation error when any payload is undecodable.
 */
Status refresh_all_dependency_rows(Package& package);

} // namespace libuasset
