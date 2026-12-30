// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "package/package_sections.h"
#include "package/package_summary.h"
#include "package/package_tables.h"

namespace libuasset {

/**
 * Tagged byte storage used for a package's original source buffer.
 *
 * Owned storage is a shared immutable vector (copying a Package shares it).
 * Mapped storage is a read-only view into an externally owned mapping held by
 * a shared lifetime token, so memory-mapped opens avoid copying the file.
 */
class ByteStorage {
  public:
    /** Constructs empty owned storage. */
    ByteStorage() = default;

    /**
     * Wraps an owning vector.
     *
     * @param bytes Bytes to own.
     */
    explicit ByteStorage(std::vector<std::uint8_t> bytes)
        : owned_(std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes))) {}

    /**
     * Wraps a borrowed read-only view with a lifetime owner token.
     *
     * @param view Borrowed bytes; must remain valid while owner is alive.
     * @param owner Shared token keeping the mapped region alive.
     * @return Mapped byte storage.
     */
    static ByteStorage from_mapped(std::span<const std::uint8_t> view,
                                   std::shared_ptr<const void> owner) {
        ByteStorage storage;
        storage.mapped_owner_ = std::move(owner);
        storage.mapped_data_ = view.data();
        storage.mapped_size_ = view.size();
        return storage;
    }

    /** True when storage is backed by a mapped region. */
    bool is_mapped() const noexcept {
        return mapped_owner_ != nullptr;
    }

    /** Returns the number of stored bytes. */
    std::size_t size() const noexcept {
        return owned_ != nullptr ? owned_->size() : mapped_size_;
    }

    /** Returns true when no bytes are stored. */
    bool empty() const noexcept {
        return size() == 0U;
    }

    /** Returns a pointer to stored bytes, or nullptr when empty. */
    const std::uint8_t* data() const noexcept {
        if (owned_ != nullptr) {
            return owned_->data();
        }
        return mapped_data_;
    }

    /** Returns the byte at index; index must be in range. */
    std::uint8_t operator[](std::size_t index) const noexcept {
        return data()[index];
    }

    /** Returns the first byte pointer. */
    const std::uint8_t* begin() const noexcept {
        return data();
    }

    /** Returns the one-past-last byte pointer. */
    const std::uint8_t* end() const noexcept {
        return data() + size();
    }

    /**
     * Replaces contents with an owned copy of [first, last).
     *
     * @param first Input iterator.
     * @param last End iterator.
     */
    template <typename InputIterator> void assign(InputIterator first, InputIterator last) {
        mapped_owner_.reset();
        mapped_data_ = nullptr;
        mapped_size_ = 0U;
        std::shared_ptr<std::vector<std::uint8_t>> bytes =
            std::make_shared<std::vector<std::uint8_t>>(first, last);
        owned_ = std::move(bytes);
    }

    /** Clears contents. */
    void clear() noexcept {
        owned_.reset();
        mapped_owner_.reset();
        mapped_data_ = nullptr;
        mapped_size_ = 0U;
    }

    /** Implicit borrowing view suitable for existing span-based readers. */
    operator std::span<const std::uint8_t>() const noexcept {
        const std::uint8_t* bytes = data();
        const std::size_t count = size();
        return count == 0U ? std::span<const std::uint8_t>()
                           : std::span<const std::uint8_t>(bytes, count);
    }

    /** Returns an owned copy of the stored bytes. */
    std::vector<std::uint8_t> copy() const {
        const std::size_t count = size();
        if (count == 0U) {
            return {};
        }
        const std::uint8_t* bytes = data();
        return std::vector<std::uint8_t>(bytes, bytes + count);
    }

    /** Implicit copy conversion for existing vector-typed consumers. */
    operator std::vector<std::uint8_t>() const {
        return copy();
    }

    friend bool operator==(const std::vector<std::uint8_t>& left, const ByteStorage& right) {
        return left == right.copy();
    }
    friend bool operator==(const ByteStorage& left, const std::vector<std::uint8_t>& right) {
        return left.copy() == right;
    }

  private:
    std::shared_ptr<const std::vector<std::uint8_t>> owned_;
    std::shared_ptr<const void> mapped_owner_;
    const std::uint8_t* mapped_data_ = nullptr;
    std::size_t mapped_size_ = 0U;
};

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
    std::uint64_t size() const noexcept {
        return end >= offset ? end - offset : 0;
    }
};

/** One staged package trailer lookup entry and its local payload bytes. */
struct TrailerPayloadStage {
    /** Access mode: 0 local, 1 referenced, 2 virtualized. */
    std::uint8_t access_mode = 0U;
    /** Stored EPayloadFlags (only None is defined). */
    std::uint16_t flags = 0U;
    /** Stored EPayloadFilterReason bitmask. */
    std::uint16_t filter_flags = 0U;
    /** Payload identifier FIoHash bytes. */
    std::array<std::uint8_t, 20> identifier{};
    /** Referenced external absolute offset, or -1 for virtualized/local. */
    std::int64_t offset_in_file = -1;
    /** Stored compressed size for nonlocal entries. */
    std::uint64_t compressed_size = 0U;
    /** Stored raw size for every entry. */
    std::uint64_t raw_size = 0U;
    /** Complete method-None FCompressedBuffer bytes for local entries. */
    std::vector<std::uint8_t> encoded_payload;
};

/**
 * Proof contract for appending one export to a loaded package.
 *
 * Loaded-package export append is authorized only when the caller supplies an
 * explicit proof path and the writer can independently verify every moved
 * original and new export before publishing.
 */
enum class LoadedExportAppendProof : std::uint8_t {
    /** No proof supplied; loaded export append is refused. */
    none = 0,
    /**
     * Caller asserts the entry plus payload is a canonical offset-independent
     * UObject payload provable by the writer's native/tagged proof.
     */
    canonical_offset_independent_uobject = 1,
};

/** Policy for semantic validation findings during load and report generation. */
enum class ValidationMode : std::uint8_t {
    /** Keep semantic anomalies as warning diagnostics. */
    lenient = 0,
    /** Escalate semantic anomalies to errors and reject package load. */
    strict = 1,
    /** Drop semantic warning diagnostics without failing. */
    suppress_warnings = 2,
};

/**
 * Origin of one current export row relative to the loaded source package.
 *
 * The writer uses this explicit provenance to authorize generic table edits
 * while retaining its independent payload and header proof checks.
 */
enum class ExportRowOrigin : std::uint8_t {
    /** Row is the original export at original_index (payload may be replaced). */
    original = 0,
    /** Row is the original export at original_index with entry fields changed. */
    modified = 1,
    /** Row duplicates the original export at original_index under a new index. */
    duplicated = 2,
    /** Row was newly authored and has no original source row. */
    appended = 3,
};

/**
 * Provenance recorded for one current export table row.
 */
struct ExportRowProvenance {
    /** How the row relates to the loaded source package. */
    ExportRowOrigin origin = ExportRowOrigin::original;
    /** Zero-based original export index for original/modified/duplicated rows. */
    std::uint32_t original_index = 0U;
};

/** Header section bits authorized for reserialization by a transaction. */
namespace reconstruction_section {
inline constexpr std::uint64_t names = 1ULL << 0U;
inline constexpr std::uint64_t soft_paths = 1ULL << 1U;
inline constexpr std::uint64_t gatherable = 1ULL << 2U;
inline constexpr std::uint64_t metadata = 1ULL << 3U;
inline constexpr std::uint64_t imports = 1ULL << 4U;
inline constexpr std::uint64_t exports = 1ULL << 5U;
inline constexpr std::uint64_t depends = 1ULL << 6U;
inline constexpr std::uint64_t soft_refs = 1ULL << 7U;
inline constexpr std::uint64_t searchable = 1ULL << 8U;
inline constexpr std::uint64_t import_type_hierarchies = 1ULL << 9U;
inline constexpr std::uint64_t registry = 1ULL << 10U;
} // namespace reconstruction_section

/**
 * Explicit reconstruction provenance authorized by a package transaction.
 *
 * When present, the writer permits known header sections to be rebuilt from
 * the in-memory package model and interprets export_rows as the authoritative
 * mapping from current rows to original source rows. Payload relocation and
 * dependency/offset integrity are still independently proved.
 */
struct PackageReconstructionProof {
    /** True when a validated authoring operation supplied provenance. */
    bool present = false;
    /** Header sections actually reserialized and independently validated. */
    std::uint64_t rebuilt_sections_mask = 0U;
    /** One provenance record per current export row. */
    std::vector<ExportRowProvenance> export_rows;
    /** True when a table/structural edit requires independent relocation proof. */
    bool structural_changes = false;
};

/**
 * Options controlling package loading.
 */
struct OpenOptions {
    /** True to verify the stored SavedHash while loading. */
    bool verify_saved_hash = false;
    /** True to enforce target-engine compatibility while loading. */
    bool require_compatible_engine = false;
    /** Semantic validation policy applied to load-time semantic findings. */
    ValidationMode validation_mode = ValidationMode::lenient;
    /** Requested target engine version for the compatibility predicate. */
    EngineVersion target_engine{};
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
    /** Effective parsing limits applied when the package was opened. */
    ParseLimits limits{};
    /** Semantic validation policy applied when the package was opened. */
    ValidationMode validation_mode = ValidationMode::lenient;
    /** True when the package was parsed from a file or memory buffer. */
    bool loaded_from_source = false;
    /** True for packages created by create_empty_package. */
    bool programmatic = false;
    /** True when a mutation has changed the package. */
    bool modified = false;
    /** True when the package uses byte-swapped encoding. */
    bool byte_swapped = false;
    /** Full original package bytes or mapped read-only view when loaded_from_source. */
    ByteStorage original_bytes;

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
    /** True when world-tile section bytes were authored or edited after load. */
    bool world_tile_modified = false;
    /** Proof contract for each appended loaded export; shorter vectors mean no proof. */
    std::vector<LoadedExportAppendProof> loaded_export_append_proofs;
    /** True when loaded/public edits supplied a trailer override. */
    bool trailer_override = false;
    /** True when the override keeps an authored trailer. */
    bool authored_trailer_present = false;
    /** Authored trailer format version (1 or 2). */
    std::int32_t authored_trailer_version = 2;
    /** Authored trailer lookup entries and encoded local payload bytes. */
    std::vector<TrailerPayloadStage> authored_trailer_payloads;
    /** True when the caller supplied fully reconstructed bulk-region payload bytes. */
    bool bulk_region_override = false;
    /** Reconstructed bulk data payload bytes appended at BulkDataStartOffset. */
    std::vector<std::uint8_t> staged_bulk_region;
    /** Name count parsed from source, used to detect loaded name-table edits. */
    std::size_t loaded_name_count = 0U;
    /** Offset of the trailing package file tag in the source buffer. */
    std::uint64_t end_tag_offset = 0;
    /** Diagnostics collected during load/validation. */
    Diagnostics diagnostics;
    /**
     * Semantic warning findings hidden from public diagnostics by suppress
     * mode but retained for later lenient or strict layered validation reports.
     */
    Diagnostics suppressed_diagnostics;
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
    /** Explicit reconstruction provenance set by an authoring transaction. */
    PackageReconstructionProof reconstruction;

    /** Returns the number of export table entries. */
    std::size_t export_count() const noexcept {
        return exports.size();
    }
    /** Returns the number of import table entries. */
    std::size_t import_count() const noexcept {
        return imports.size();
    }
    /** Returns the number of name table entries. */
    std::size_t name_count() const noexcept {
        return names.size();
    }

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
     * Adds or reuses a name.
     *
     * Programmatic packages intern names normally. Loaded packages only append
     * new entries at the end of the table: existing entries keep their indices,
     * slots and bytes so opaque references remain valid. Duplicate names return
     * the existing index without mutation.
     *
     * @param utf8 UTF-8 name text.
     * @param out_index Receives the existing or newly appended name index.
     * @return Empty Status on success, invalid_argument for bad UTF-8/full
     *         table, or unsupported_operation when the package is neither loaded
     *         from source nor programmatic.
     */
    Status add_name(std::string_view utf8, std::uint32_t& out_index);
    /**
     * Appends an import to a programmatic or loaded package after validating names.
     *
     * Loaded packages only append at the end with validated names, acyclic
     * outers and unchanged existing indices.
     *
     * @param entry Import entry to append.
     * @param out_index Receives the new import index.
     * @return Empty Status on success or an error describing the failure.
     */
    Status add_import(const ImportEntry& entry, std::uint32_t& out_index);
    /**
     * Appends an export and its payload to a programmatic package, or to a
     * loaded package only with explicit offset-independent proof.
     *
     * Loaded appends preserve every existing index and only append at the end.
     * Existing header/body geometry must satisfy the writer relocation proof;
     * unsafe opaque, offset-table, trailer, gap or unknown layouts are rejected
     * before mutation. The export payload must satisfy the supplied proof
     * contract.
     *
     * @param entry New export metadata.
     * @param payload New export payload bytes.
     * @param out_index Receives the appended export index.
     * @param proof Proof contract for loaded packages; ignored for programmatic
     * packages.
     * @return Empty Status or a structured failure error.
     */
    Status add_export(const ExportEntry& entry, std::span<const std::uint8_t> payload,
                      std::uint32_t& out_index,
                      LoadedExportAppendProof proof = LoadedExportAppendProof::none);
};

/**
 * Returns the end of the package payload region before its trailing end tag.
 *
 * Payload bytes are bounded by the end tag when it precedes the physical file
 * end. Packages without a usable end-tag offset use the total file size.
 *
 * @param file_size Total package buffer byte count.
 * @param end_tag_offset Trailing package end-tag offset, or zero when absent.
 * @return End offset for payload range validation.
 */
std::uint64_t payload_region_end(std::uint64_t file_size, std::uint64_t end_tag_offset) noexcept;

/**
 * Tightens the payload-region end to exclude parsed trailing sections.
 *
 * Starts from payload_region_end and selects the earliest parsed offset-table
 * block range or non-bulk offset-table row at or after minimum_offset that
 * starts before the end tag. This excludes offset-table overflow chains and
 * other explicitly indexed sections that can precede the end tag after bulk or
 * additional-data bytes.
 *
 * @param package Package supplying the parsed layout and offset table.
 * @param minimum_offset Lower offset bound for candidate section ranges.
 * @return End offset for payload range validation.
 */
std::uint64_t package_payload_region_end(const Package& package,
                                         std::uint64_t minimum_offset) noexcept;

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

/** Retains the supplied storage without copying its bytes during parsing. */
ValueResult<Package> load_package_from_storage(ByteStorage storage, const OpenOptions& options);
/**
 * Loads a package from a borrowed read-only buffer kept alive by owner.
 *
 * Used by memory-mapped file input; the Package retains owner instead of
 * copying the bytes. The buffer must stay valid and immutable for owner's
 * lifetime.
 *
 * @param bytes Borrowed package bytes.
 * @param owner Shared lifetime token for the buffer/mapping.
 * @param options Load options.
 * @return Parsed Package, or Error with source context.
 */
ValueResult<Package> load_package_from_mapped_memory(std::span<const std::uint8_t> bytes,
                                                     std::shared_ptr<const void> owner,
                                                     const OpenOptions& options);
/**
 * Maps a package file read-only and parses it without copying the file.
 *
 * @param path File path to map.
 * @param options Load options; source_name defaults to the path string.
 * @return Parsed Package owning the mapping, or Error with source context.
 */
ValueResult<Package> load_package_from_file_mapped(const std::filesystem::path& path,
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
 * Region classification of an unknown/intervening byte range.
 */
enum class UnknownRangeRegion : std::uint8_t {
    /** Gap within the package header region. */
    header_gap = 0,
    /** Gap between header/export/other data and the package end tag. */
    data_gap = 1,
    /** Gap at/after the package end tag (including around a trailer). */
    trailer_gap = 2,
};

/**
 * One uninterpreted byte range in the original package source buffer.
 *
 * Ranges are sorted, non-overlapping complements of parsed sections, export
 * payloads, offset table blocks, trailer and end tag. Their bytes are always
 * preserved in original_bytes.
 */
struct UnknownByteRange {
    /** Start offset in the original buffer. */
    std::uint64_t offset = 0;
    /** Byte length (nonzero). */
    std::uint64_t size = 0;
    /** Logical region classification. */
    UnknownRangeRegion region = UnknownRangeRegion::data_gap;
};

/**
 * Computes uninterpreted/unknown byte ranges of a loaded package buffer.
 *
 * @param package Parsed package; returns empty for non-source/programmatic packages.
 * @return Sorted non-overlapping unknown byte ranges.
 */
std::vector<UnknownByteRange> collect_unknown_ranges(const Package& package);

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
 * Resolves one local export to its dotted/colon canonical object path.
 *
 * The local package segment comes from the package summary name and outer
 * objects are joined from root to leaf. Redirects and external loading are not
 * applied.
 *
 * @param package Package whose tables are used.
 * @param export_index Zero-based export table index.
 * @return Stored canonical path, or invalid_argument for an invalid index and
 * malformed_structure for an invalid name reference or cyclic/too-deep outer
 * chain.
 */
ValueResult<std::string> resolve_export_object_path(const Package& package,
                                                    std::uint32_t export_index);
/**
 * Formats a soft object path as a display string using the package name table.
 *
 * Modern paths render as Package.Asset:SubPath; legacy variants render their
 * stored field forms.
 *
 * @param package Package supplying the name table.
 * @param path Soft object path to format.
 * @return Formatted path string (may be empty for a null path).
 */
std::string format_soft_object_path(const Package& package, const SoftObjectPath& path);
/**
 * Finds the first local export whose canonical path equals a path under ASCII
 * case folding.
 *
 * Exports are searched in table order; stored names are not canonicalized and
 * imports are not searched.
 *
 * @param package Package whose tables are used.
 * @param path Canonical export object path.
 * @return First matching zero-based export index, nullopt when no export
 * matches, or malformed_structure when an export path cannot be resolved.
 */
ValueResult<std::optional<std::uint32_t>> find_export_index_by_path(const Package& package,
                                                                    std::string_view path);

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
