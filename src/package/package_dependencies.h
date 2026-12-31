// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_sections.h"

namespace libuasset {

class NameTable;

/** Number of aggregated dependency classes in uasset_dependency_class order. */
inline constexpr std::size_t GDependencyClassCount = 6U;
/** Number of provenance source kinds in uasset_dependency_record_source order. */
inline constexpr std::size_t GDependencyRecordSourceCount = 9U;
/** Bit mask selecting every dependency provenance source. */
inline constexpr std::uint32_t GDependencyAllSources = 0x1FFU;

/** Internal provenance source kinds matching public enum values 1..9. */
enum class DependencyRecordSource : std::uint32_t {
    import_object = 1,
    import_class = 2,
    depends = 3,
    preload = 4,
    soft_package = 5,
    soft_object_path = 6,
    registry_import = 7,
    registry_soft_package = 8,
    registry_extra = 9
};

/** Returns the source-selection bit for one provenance source kind. */
inline constexpr std::uint32_t dependency_source_bit(DependencyRecordSource source) noexcept {
    return 1U << (static_cast<std::uint32_t>(source) - 1U);
}

/**
 * Non-owning view over package tables used by shared dependency traversal.
 *
 * Full packages expose all loaded tables (sizes supply logical counts).
 * Inspection snapshots expose only selected tables; availability flags report
 * which bodies may be traversed and logical counts follow summary counts.
 */
struct DependencyTableView {
    /** Package summary supplying the package name and logical counts. */
    const PackageSummary* summary = nullptr;
    /** Name table; always present when prerequisites were checked. */
    const NameTable* names = nullptr;
    /** Logical import count used for package-index validation. */
    std::size_t import_count = 0U;
    /** Logical export count used for package-index validation. */
    std::size_t export_count = 0U;
    /** True when the import table body was loaded. */
    bool imports_available = false;
    /** True when the export table body was loaded. */
    bool exports_available = false;
    /** True when the depends map body was loaded. */
    bool depends_available = false;
    /** True when the preload dependency array body was loaded. */
    bool preload_available = false;
    /** True when the soft package reference list body was loaded. */
    bool soft_package_references_available = false;
    /** True when the soft object path table body was loaded. */
    bool soft_object_paths_available = false;
    /** True when the asset registry dependency data was loaded. */
    bool registry_available = false;
    /** Loaded import entries. */
    std::span<const ImportEntry> imports;
    /** Loaded export entries. */
    std::span<const ExportEntry> exports;
    /** Loaded per-export depends map lists. */
    std::span<const std::vector<std::int32_t>> depends_export_dependencies;
    /** Loaded flat preload dependency array. */
    std::span<const std::int32_t> preload_dependencies;
    /** Loaded soft package reference names. */
    std::span<const NameRef> soft_package_references;
    /** Loaded soft object path entries. */
    std::span<const SoftObjectPath> soft_object_paths;
    /** Loaded asset registry dependency data, or nullptr when unavailable. */
    const RegistryDependencyData* registry_dependency = nullptr;
};

/**
 * One detailed dependency provenance row.
 *
 * source_index addresses the source table/list (import index, owning export
 * index, soft reference index, soft path index, or extra dependency index).
 * target_package_index is the raw package index for depends/preload/local
 * target rows and the import package index for registry import rows; zero when
 * the source is not package-index addressed. target_package and
 * target_object_path hold stored-row resolved UTF-8 text or are empty when
 * unavailable, unqualified, or not implied by the layout; provenance never
 * fabricates paths, used-in-game defaults, or payload-derived references.
 */
struct DependencyRecord {
    /** Provenance source kind value matching the public enum. */
    std::uint32_t source = 0U;
    /** Source table/list/export index. */
    std::uint32_t source_index = 0U;
    /** Raw target package index or zero when not index-addressed. */
    std::int32_t target_package_index = 0;
    /** Preload dependency category 1..4, or zero otherwise. */
    std::uint32_t preload_category = 0U;
    /** Raw asset registry extra dependency flags, or zero otherwise. */
    std::uint32_t registry_extra_flags = 0U;
    /** Resolved target package name. */
    std::string target_package;
    /** Resolved target object or class path. */
    std::string target_object_path;
};

/** Ordered hard and soft external dependency name lists. */
struct PackageDependencyNames {
    /** Hard dependency package names. */
    std::vector<std::string> hard;
    /** Soft dependency package names. */
    std::vector<std::string> soft;
};

/**
 * Collected aggregated dependency classes and optional provenance records.
 *
 * classes is indexed by public uasset_dependency_class values (0..5).
 * records are emitted in source-kind order then serialized/source order.
 */
struct DependencyCollection {
    /** Aggregated classes in public dependency-class order. */
    std::array<std::vector<std::string>, GDependencyClassCount> classes;
    /** Ordered preload dependency edges. */
    std::vector<PackagePreloadDependencyEdge> preload_edges;
    /** Detailed provenance records in deterministic source order. */
    std::vector<DependencyRecord> records;
};

/**
 * Builds a fully available view over one parsed package.
 *
 * @param package Package whose tables are exposed.
 * @return Non-owning view referencing the package tables.
 */
DependencyTableView make_package_dependency_table_view(const Package& package);

/**
 * Collects dependency classes and optional provenance records from a view.
 *
 * The traversal is shared by full packages, simple snapshots, and selective
 * inspection snapshots. Only sources selected in source_mask contribute to
 * both aggregated classes and records. When out_records is null provenance
 * rows and per-row path resolution are skipped; aggregated output is identical.
 *
 * @param view Non-owning table view.
 * @param source_mask Bitwise OR of dependency_source_bit values.
 * @param out_records Optional provenance record output.
 * @return Aggregated collection or malformed/unsupported Error.
 */
ValueResult<DependencyCollection> collect_dependencies(const DependencyTableView& view,
                                                       std::uint32_t source_mask,
                                                       std::vector<DependencyRecord>* out_records);

/**
 * Projects aggregated dependency sets into ordered hard and soft name lists.
 *
 * @param set Aggregated dependency sets to project.
 * @return Deduplicated hard and soft names in source ordering.
 */
PackageDependencyNames project_package_dependency_names(const PackageDependencySet& set);

} // namespace libuasset
