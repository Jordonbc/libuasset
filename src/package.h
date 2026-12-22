#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "binary_types.h"
#include "error.h"
#include "parse_limits.h"
#include "package_sections.h"
#include "package_summary.h"
#include "package_tables.h"
#include "versioning.h"

namespace libuasset {

/**
 * Half-open byte range of a package section within the original buffer.
 */
struct SectionRange {
    /** Start offset in bytes from the start of the package buffer. */
    std::uint64_t offset = 0;
    /** End offset in bytes (exclusive). */
    std::uint64_t end = 0;
    /** True when the section is present in the package. */
    bool present = false;

    /** Returns the range length, or 0 when end precedes offset. */
    std::uint64_t size() const noexcept { return end >= offset ? end - offset : 0; }
};

/**
 * Options controlling package loading.
 */
struct OpenOptions {
    /** True to verify the stored SavedHash while loading. */
    bool verify_saved_hash = false;
    /** Bounded parsing limits applied to untrusted input. */
    ParseLimits limits{};
    /** Diagnostic source label prefixed into error messages; may be empty. */
    std::string source_name;
};

/**
 * In-memory representation of a parsed or programmatically created package.
 *
 * A package loaded from source retains original_bytes for preservation and
 * raw payload views. Mutations set modified; table additions are only allowed
 * when programmatic is true. SectionRange fields describe original-buffer
 * ranges of the corresponding sections.
 */
struct Package {
    /** True when the package was parsed from a file or memory buffer. */
    bool loaded_from_source = false;
    /** True for packages created by create_empty_package. */
    bool programmatic = false;
    /** True when a mutation has changed the package. */
    bool modified = false;
    /** True when the package uses byte-swapped encoding. */
    bool byte_swapped = false;
    /** Full original package bytes when loaded_from_source is true. */
    std::vector<std::uint8_t> original_bytes;

    /** Parsed package summary header. */
    PackageSummary summary;
    /** Name table. */
    NameTable names;
    /** Soft object path table. */
    SoftObjectPathTable soft_object_paths;
    /** Gatherable text section. */
    GatherableTextSection gatherable_text;
    /** Localization metadata section. */
    MetadataSection metadata;
    /** Import table. */
    ImportTable imports;
    /** Export table. */
    ExportTable exports;
    /** Per-export dependency map. */
    DependsMap depends_map;
    /** Soft package reference list. */
    SoftPackageReferenceList soft_package_references;
    /** Searchable names section. */
    SearchableNamesSection searchable_names;
    /** Object thumbnail table. */
    ThumbnailSection thumbnails;
    /** Asset registry section. */
    AssetRegistrySection asset_registry;
    /** World tile info section. */
    WorldTileInfoSection world_tile_info;
    /** Import type hierarchy section. */
    ImportTypeHierarchySection import_type_hierarchies;
    /** Preload dependencies list. */
    std::vector<std::int32_t> preload_dependencies;
    /** Legacy offset table, when present. */
    OffsetTable offset_table;
    /** Opt-in canonical primary offset table for programmatic writes only. */
    bool write_primary_spot = false;
    /** Package trailer lookup table info. */
    PackageTrailerInfo trailer;
    /** True when a package trailer was present in the source. */
    bool has_trailer = false;
    /** Offset of the trailing package file tag in the source buffer. */
    std::uint64_t end_tag_offset = 0;
    /** Diagnostics collected during load/validation. */
    Diagnostics diagnostics;
    /** True when the stored SavedHash was verified and matched. */
    bool saved_hash_verified = false;

    /** Range of the package summary. */
    SectionRange summary_range;
    /** Range of the name table. */
    SectionRange name_range;
    /** Range of the soft object path table. */
    SectionRange soft_path_range;
    /** Range of the gatherable text section. */
    SectionRange gatherable_range;
    /** Range of the localization metadata section. */
    SectionRange metadata_range;
    /** Range of the import table. */
    SectionRange import_range;
    /** Range of the export table. */
    SectionRange export_range;
    /** Range of the depends map. */
    SectionRange depends_range;
    /** Range of the soft package reference list. */
    SectionRange soft_ref_range;
    /** Range of the searchable names section. */
    SectionRange searchable_range;
    /** Range of the import type hierarchy section. */
    SectionRange ith_range;
    /** Range of the thumbnail table. */
    SectionRange thumbnail_table_range;
    /** Ranges of individual thumbnail payloads. */
    std::vector<SectionRange> thumbnail_payload_ranges;
    /** Range of the main asset registry data. */
    SectionRange registry_main_range;
    /** Range of the registry dependency data. */
    SectionRange registry_dep_range;
    /** Range of the world tile info section. */
    SectionRange world_tile_range;
    /** Range of the preload dependency list. */
    SectionRange preload_range;

    /**
     * Per-export replacement payloads; an engaged optional supplies the
     * payload instead of the original source bytes.
     */
    std::vector<std::optional<std::vector<std::uint8_t>>> export_payload_overrides;
    /** Original serial offsets of exports from the source header. */
    std::vector<std::int64_t> original_export_offsets;
    /** Original serial sizes of exports from the source header. */
    std::vector<std::int64_t> original_export_sizes;

    /** Returns the number of export table entries. */
    std::size_t export_count() const noexcept { return exports.entries().size(); }
    /** Returns the number of import table entries. */
    std::size_t import_count() const noexcept { return imports.entries().size(); }
    /** Returns the number of name table entries. */
    std::size_t name_count() const noexcept { return names.entries().size(); }

    /**
     * Obtains a borrowed view of an export payload.
     *
     * The span points either into an override payload or into original_bytes
     * and is invalidated by mutations or package destruction.
     *
     * @param export_index Export table index.
     * @param out Span receiving the payload bytes.
     * @return True when the index is valid and a payload is available.
     */
    bool get_export_payload(std::uint32_t export_index,
                            std::span<const std::uint8_t>& out) const noexcept;
    /**
     * Replaces an export payload and optionally its script offset range.
     *
     * Script offsets must be 0/0 when the package version does not serialize
     * them; otherwise either both are 0 or 0 <= start <= end <= bytes.size().
     * Marks the package modified on success.
     *
     * @param export_index Export table index.
     * @param bytes New serialized payload bytes.
     * @param script_start Script serialization start offset within bytes.
     * @param script_end Script serialization end offset within bytes.
     * @return Empty Status on success, or invalid_argument error.
     */
    Status set_export_payload(std::uint32_t export_index, std::span<const std::uint8_t> bytes,
                              std::int64_t script_start, std::int64_t script_end);
    /**
     * Replaces package flags, rejecting unsupported unversioned/cooked flags.
     *
     * @param flags New package flag bits.
     * @return Empty Status on success, or unsupported_unversioned /
     *         unsupported_cooked error.
     */
    Status set_package_flags(std::uint32_t flags);

    /**
     * Adds or reuses a name in a programmatic package.
     *
     * @param utf8 UTF-8 name text.
     * @param out_index Receives the existing or newly appended name index.
     * @return Empty Status on success, invalid_argument for bad UTF-8/full
     *         table, or unsupported_operation for a loaded package.
     */
    Status add_name(std::string_view utf8, std::uint32_t& out_index);
    /**
     * Appends an import in a programmatic package after validating names.
     *
     * @param entry Import entry to append.
     * @param out_index Receives the new import index.
     * @return Empty Status on success or an error describing the failure.
     */
    Status add_import(const ImportEntry& entry, std::uint32_t& out_index);
    /**
     * Appends an export and its payload in a programmatic package.
     *
     * @param entry Export entry; serial size/offset are replaced by the payload
     *        size and initial offset 0.
     * @param payload Initial serialized payload bytes.
     * @param out_index Receives the new export index.
     * @return Empty Status on success or an error describing the failure.
     */
    Status add_export(const ExportEntry& entry, std::span<const std::uint8_t> payload,
                      std::uint32_t& out_index);
};

/**
 * Loads and parses a package from a memory buffer, retaining a copy.
 *
 * Verification limits, saved hash verification, diagnostics, and structural
 * validation are applied according to options.
 *
 * @param bytes Input package bytes.
 * @param options Load options.
 * @return Parsed Package, or Error with source context.
 */
ValueResult<Package> load_package_from_memory(std::span<const std::uint8_t> bytes,
                                              const OpenOptions& options);
/**
 * Reads and parses a package file after rejecting unsupported path types and
 * cooked split companion segments.
 *
 * @param path File path to read.
 * @param options Load options; source_name defaults to the path string.
 * @return Parsed Package, or Error with source context.
 */
ValueResult<Package> load_package_from_file(const std::filesystem::path& path,
                                            const OpenOptions& options);
/**
 * Creates an empty programmatic package with a "None" name at index 0 and
 * default sections prepared for table additions.
 *
 * @return New programmatic Package.
 */
ValueResult<Package> create_empty_package();

/**
 * Rejects file extensions that identify unsupported containers, split cooked
 * segments, or text structured archives.
 *
 * @param path Candidate package path.
 * @return Empty Status when the path type is potentially supported, or
 *         unsupported_segment/container/text_format error.
 */
Status classify_package_path(const std::filesystem::path& path);
/**
 * Rejects a package when companion split segment files exist next to its stem.
 *
 * @param path Package path whose siblings are checked.
 * @return Empty Status when no companion segments exist, or unsupported_segment.
 */
Status check_split_segments(const std::filesystem::path& path);

/**
 * Resolves an FName reference to UTF-8, appending "_<number>" when nonzero.
 *
 * @param package Package whose name table is used.
 * @param reference FName reference to resolve.
 * @return Resolved UTF-8 text or malformed_structure Error on bad index.
 */
ValueResult<std::string> resolve_name_ref(const Package& package, const NameRef& reference);
/**
 * Resolves a package index to a dotted/colon object path.
 *
 * Null indices resolve to an empty string. Local export chains are walked to
 * their outermost object; import chains include the import package name.
 *
 * @param package Package whose tables are used.
 * @param package_index Raw package index.
 * @param package_path_hint Optional package path prefix.
 * @return Resolved object path or malformed_structure Error on invalid/cyclic
 *         outer chains. This resolves the stored path only; core redirects and
 *         redirector fix-ups are not applied implicitly.
 */
ValueResult<std::string> resolve_object_path(const Package& package, std::int32_t package_index,
                                             std::string_view package_path_hint = {});

/**
 * One ordered preload dependency edge derived from export fields and the
 * summary preload array.
 */
struct PackagePreloadDependencyEdge {
    /** Export index owning the dependency range. */
    std::int32_t source_export_index = -1;
    /** Ordering category 1..4 from Specifications/09-Dependencies.md section 5. */
    std::int32_t category = 0;
    /** Raw package index stored in the preload array. */
    std::int32_t target_package_index = 0;
    /** Resolved containing package name for imports, or empty when local/unresolved. */
    std::string target_package_name;
};

/**
 * Package-level dependency sets aggregated from parsed sections only.
 *
 * Classes are kept distinct as required by Specifications/09-Dependencies.md
 * section 7; no project-wide indexing or external package loading is done.
 */
struct PackageDependencySet {
    /** Hard dependencies from imports, class packages, and DependsMap imports. */
    std::vector<std::string> hard_packages;
    /** Soft package declarations from the soft package reference list. */
    std::vector<std::string> soft_package_declarations;
    /** Soft path package parts from the soft object path table. */
    std::vector<std::string> soft_object_path_packages;
    /** Registry-derived used-in-game import packages. */
    std::vector<std::string> registry_used_import_packages;
    /** Registry-derived used-in-game soft package declarations. */
    std::vector<std::string> registry_used_soft_packages;
    /** Registry-derived extra package dependency names. */
    std::vector<std::string> registry_extra_packages;
    /** Ordered preload dependency edges when present. */
    std::vector<PackagePreloadDependencyEdge> preload_edges;
};

/**
 * Aggregates package-level dependency sets from the parsed package sections.
 *
 * Self-references are excluded from the reported external package name sets;
 * underlying sections are unchanged. The function performs no external file
 * access and does not resolve imported objects beyond their containing package
 * name. Unresolvable entries are skipped or represented by an empty name.
 *
 * @param package Parsed package to inspect.
 * @return Aggregated dependency sets or malformed_structure Error for an
 *         invalid outer chain encountered during resolution.
 */
ValueResult<PackageDependencySet> collect_package_dependencies(const Package& package);

} // namespace libuasset
