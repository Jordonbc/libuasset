// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/byte_source.h"
#include "package/package_sections.h"
#include "package/package_summary.h"
#include "package/package_tables.h"

namespace libuasset {

/** Bit mask selecting all optional package sections for selective inspection. */
inline constexpr std::uint32_t kInspectionAll = 0x0000FFFFU;

/** Bit flags selecting optional package sections for selective inspection. */
inline constexpr std::uint32_t kInspectionNames = 0x00000001U;
inline constexpr std::uint32_t kInspectionImports = 0x00000002U;
inline constexpr std::uint32_t kInspectionExports = 0x00000004U;
inline constexpr std::uint32_t kInspectionDepends = 0x00000008U;
inline constexpr std::uint32_t kInspectionPreloadDependencies = 0x00000010U;
inline constexpr std::uint32_t kInspectionSoftPackageReferences = 0x00000020U;
inline constexpr std::uint32_t kInspectionSoftObjectPaths = 0x00000040U;
inline constexpr std::uint32_t kInspectionSearchableNames = 0x00000080U;
inline constexpr std::uint32_t kInspectionImportTypeHierarchies = 0x00000100U;
inline constexpr std::uint32_t kInspectionGatherableText = 0x00000200U;
inline constexpr std::uint32_t kInspectionPackageMetadata = 0x00000400U;
inline constexpr std::uint32_t kInspectionWorldTileInfo = 0x00000800U;
inline constexpr std::uint32_t kInspectionThumbnails = 0x00001000U;
inline constexpr std::uint32_t kInspectionAssetRegistry = 0x00002000U;
inline constexpr std::uint32_t kInspectionOffsetTable = 0x00004000U;
inline constexpr std::uint32_t kInspectionTrailer = 0x00008000U;

/**
 * Immutable snapshot produced by bounded selective package section inspection.
 *
 * Contains only the parsed summary and selected table snapshots. It is never a
 * writable Package and does not retain the input buffer.
 */
struct SectionInspectionSnapshot {
    /** Caller-requested table selection bits. */
    std::uint32_t requested_sections = 0U;
    /** Effective table selection bits including validation dependencies. */
    std::uint32_t loaded_sections = 0U;
    /** Total inspected input byte count. */
    std::uint64_t file_size = 0U;
    /** Parsed package summary. */
    PackageSummary summary;
    /** Decoded name table when the name table was loaded. */
    NameTable names;
    /** Decoded import entries when the import table was loaded. */
    std::vector<ImportEntry> imports;
    /** Decoded export entries when the export table was loaded. */
    std::vector<ExportEntry> exports;
    /** Decoded per-export dependency lists when the depends map was loaded. */
    std::vector<std::vector<std::int32_t>> depends_export_dependencies;
    /** Decoded flat preload dependency package-index array when loaded. */
    std::vector<std::int32_t> preload_dependencies;
    /** Decoded soft package reference names when loaded. */
    std::vector<NameRef> soft_package_references;
    /** Decoded soft object path entries when loaded. */
    std::vector<SoftObjectPath> soft_object_paths;
    /** Decoded searchable-name map entries when loaded. */
    std::vector<SearchableNameEntry> searchable_names;
    /** Decoded import type hierarchy entries when loaded. */
    std::vector<ImportTypeHierarchyEntry> import_type_hierarchies;
    /** Decoded gatherable text entries when loaded. */
    std::vector<GatherableTextData> gatherable_text;
    /** Decoded package metadata section when loaded. */
    MetadataSection metadata;
    /** Decoded thumbnail table entries when loaded. */
    std::vector<ThumbnailTableEntry> thumbnails;
    /** Decoded asset registry section when loaded. */
    AssetRegistrySection asset_registry;
    /** Decoded world tile info section when loaded. */
    WorldTileInfoSection world_tile_info;
    /** Decoded legacy offset table when loaded. */
    OffsetTable offset_table;
    /** Decoded package trailer when loaded. */
    PackageTrailerInfo trailer;
    /** Number of diagnostics recorded while parsing selected sections. */
    std::uint32_t diagnostic_count = 0U;
};

/**
 * Parses and validates only the requested package summary and table sections.
 *
 * Summary parsing always runs. Name, import, export, depends, preload,
 * soft-package-reference, soft-object-path, searchable-names, import-type-
 * hierarchy, gatherable-text, package-metadata, thumbnail, asset-registry,
 * world-tile-info, legacy-offset-table and package-trailer sections are parsed
 * only when requested or required as a validation dependency. Unselected table
 * bodies and the package end tag are neither read nor validated unless needed
 * to locate a selected trailer.
 *
 * @param bytes Input package bytes; retained only for the duration of the call.
 * @param requested_sections Bitwise OR of kInspection* section flag values.
 * @param limits Bounded parsing limits.
 * @return Immutable snapshot or structured Error.
 */
ValueResult<SectionInspectionSnapshot> inspect_package_sections(std::span<const std::uint8_t> bytes,
                                                                std::uint32_t requested_sections,
                                                                const ParseLimits& limits);

/**
 * Parses and validates selected sections from a random-access byte source.
 *
 * Semantics match inspect_package_sections; only summary fields and selected
 * section bytes are requested from the source.
 *
 * @param source Non-null shared byte source.
 * @param requested_sections Bitwise OR of kInspection* section flag values.
 * @param limits Bounded parsing limits.
 * @return Immutable snapshot or structured Error.
 */
ValueResult<SectionInspectionSnapshot>
inspect_package_sections_source(const std::shared_ptr<const ByteSource>& source,
                                std::uint32_t requested_sections, const ParseLimits& limits);

/** Resolves one NameRef using snapshot decoded name-table entries. */
bool resolve_inspection_name(const SectionInspectionSnapshot& snapshot, const NameRef& reference,
                             std::string& out);

/** Returns true when a NameRef refers to the None name in the snapshot. */
bool snapshot_is_none(const SectionInspectionSnapshot& snapshot, const NameRef& reference);

/** Formats one decoded soft object path using snapshot name-table entries. */
std::string format_inspection_soft_object_path(const SectionInspectionSnapshot& snapshot,
                                               const SoftObjectPath& path);

} // namespace libuasset
