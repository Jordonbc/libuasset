// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_writer.h"

namespace libuasset {

struct PackageReferenceMaps;

/** Persisted export object flag bits that may be authored on uncooked objects. */
inline constexpr std::uint32_t kAuthorableObjectFlagClassDefaultObject = 0x00000010U;
/** Mask of object flag bits supported by generic authoring. */
inline constexpr std::uint32_t kAuthorableObjectFlagsMask = kAuthorableObjectFlagClassDefaultObject;

/** Field updates applied by PackageTransaction::modify_export. */
struct ExportEntryPatch {
    /** Replacement class package index. */
    std::optional<std::int32_t> class_index;
    /** Replacement super package index. */
    std::optional<std::int32_t> super_index;
    /** Replacement template/archetype package index. */
    std::optional<std::int32_t> template_index;
    /** Replacement outer package index. */
    std::optional<std::int32_t> outer_index;
    /** Replacement object name reference. */
    std::optional<NameRef> object_name;
    /** Replacement persisted object flags. */
    std::optional<std::uint32_t> object_flags;
    /** Replacement forced-export flag. */
    std::optional<bool> forced_export;
    /** Replacement not-for-client flag. */
    std::optional<bool> not_for_client;
    /** Replacement not-for-server flag. */
    std::optional<bool> not_for_server;
    /** Replacement inherited-instance flag. */
    std::optional<bool> is_inherited_instance;
    /** Replacement export package flags. */
    std::optional<std::uint32_t> package_flags;
    /** Replacement not-always-loaded-for-editor-game flag. */
    std::optional<bool> not_always_loaded_for_editor_game;
    /** Replacement is-asset flag. */
    std::optional<bool> is_asset;
    /** Replacement generate-public-hash flag. */
    std::optional<bool> generate_public_hash;
    /** Replacement script serialization start offset. */
    std::optional<std::int64_t> script_start;
    /** Replacement script serialization end offset. */
    std::optional<std::int64_t> script_end;
};

/** Options for duplicating one export row. */
struct DuplicateExportOptions {
    /** New base name text; absent derives a unique variant from the source name. */
    std::optional<std::string> object_name;
    /** Explicit new outer package index; absent keeps the source outer. */
    std::optional<std::int32_t> outer_index;
    /**
     * Remap references to the source export inside the duplicate to the
     * duplicate and remap cloned chain header/payload references to clones.
     */
    bool remap_source_references = false;
    /**
     * Clone the transitive descendant chain instead of rejecting when source
     * has owned child exports. Cloned descendant outers always point at their
     * cloned parent; class/super/template and in-chain payload references map
     * to clones only when remap_source_references is set. Every cloned payload
     * is proved as a complete ordinary object frame in both modes.
     */
    bool include_descendants = false;
};

/** Options for removing one export row. */
struct RemoveExportOptions {
    /** Replacement target (old export index) for references to the removed row. */
    std::optional<std::uint32_t> replacement_export_index;
    /** Also remove exports descending from the removed row. */
    bool remove_descendants = false;
};

/** Options for removing one import row. */
struct RemoveImportOptions {
    /** Replacement target (old import index) for references to the removed row. */
    std::optional<std::uint32_t> replacement_import_index;
};

/**
 * Transactional copy-on-write package editor.
 *
 * All mutations apply to an isolated candidate Package. Nothing is published to
 * the live package until validate() and ordinary writer serialization succeed
 * during commit(). Any failed operation, validation failure, writer refusal or
 * exception leaves the live package untouched. Because ByteStorage is shared
 * immutably, taking the candidate copies table metadata without duplicating the
 * original source buffer bytes.
 */
class PackageTransaction {
  public:
    /**
     * Starts a transaction over target.
     *
     * @param target Live package to edit.
     */
    explicit PackageTransaction(Package& target);
    ~PackageTransaction();

    PackageTransaction(const PackageTransaction&) = delete;
    PackageTransaction& operator=(const PackageTransaction&) = delete;

    /** Staged candidate package (read-only; mutating operations go through this class). */
    const Package& candidate() const noexcept {
        return candidate_;
    }

    /**
     * Adds or reuses a name in the staged name table.
     *
     * @param utf8 UTF-8 name text.
     * @param out_index Receives existing/new index.
     * @return Empty Status or error.
     */
    Status add_name(std::string_view utf8, std::uint32_t& out_index);

    /**
     * Renames an existing non-None name entry while preserving its index.
     *
     * @param index Existing name index.
     * @param utf8 New UTF-8 name text.
     * @return Empty Status or error.
     */
    Status rename_name(std::uint32_t index, std::string_view utf8);

    /**
     * Removes one name entry and compacts the name table with full remap.
     *
     * Fails with a preservation error if any payload/header reference to the
     * removed name is opaque or unconvertible.
     *
     * @param index Old name index (not 0).
     * @return Empty Status or error.
     */
    Status remove_name(std::uint32_t index);

    /**
     * Appends an import entry to the staged import table.
     *
     * @param entry Import entry to append.
     * @param out_index Receives the new import index.
     * @return Empty Status or an error describing the validation/layout failure.
     */
    Status add_import(const ImportEntry& entry, std::uint32_t& out_index);

    /**
     * Adds an import or reuses an identical existing entry.
     *
     * @param entry Import entry to find or append.
     * @param out_index Receives existing or appended index.
     * @return Empty Status or validation/error Status.
     */
    Status add_or_reuse_import(const ImportEntry& entry, std::uint32_t& out_index);

    /**
     * Replaces one existing import entry after field validation.
     *
     * @param index Existing import index.
     * @param replacement Replacement import entry.
     * @return Empty Status or an error describing the failure.
     */
    Status modify_import(std::uint32_t index, const ImportEntry& replacement);

    /**
     * Removes one import and compacts the import table with full remap.
     *
     * @param index Old import index to remove.
     * @param options Optional replacement/remap policy.
     * @return Empty Status or an error describing the failure.
     */
    Status remove_import(std::uint32_t index, const RemoveImportOptions& options = {});

    /**
     * Appends an export with payload bytes after grounded payload proof.
     *
     * @param entry New export metadata.
     * @param payload Complete ordinary export payload bytes.
     * @param out_index Receives the new export index.
     * @return Empty Status or an error describing the failure.
     */
    Status add_export(const ExportEntry& entry, std::span<const std::uint8_t> payload,
                      std::uint32_t& out_index);

    /**
     * Duplicates one existing export row.
     *
     * With include_descendants the whole owned descendant chain is cloned
     * parent-first; in-chain header/payload references map to clones and the
     * operation fails closed on opaque payloads or lazy GUID annotations.
     *
     * @param source_index Existing export index to duplicate.
     * @param out_index Receives the new export index.
     * @param options Name, outer and reference-remap options.
     * @return Empty Status or an error describing the failure.
     */
    Status duplicate_export(std::uint32_t source_index, std::uint32_t& out_index,
                            const DuplicateExportOptions& options = {});

    /**
     * Updates selected fields of one export entry and re-proves its payload.
     *
     * @param index Export index to update.
     * @param patch Field replacements to apply.
     * @return Empty Status or an error describing the failure.
     */
    Status modify_export(std::uint32_t index, const ExportEntryPatch& patch);

    /**
     * Replaces one export payload and its script span after grounded proof.
     *
     * @param index Export index to update.
     * @param payload Replacement payload bytes.
     * @param script_start New script start offset.
     * @param script_end New script end offset.
     * @return Empty Status or an error describing the failure.
     */
    Status set_export_payload(std::uint32_t index, std::span<const std::uint8_t> payload,
                              std::int64_t script_start, std::int64_t script_end);

    /**
     * Removes one export and compacts the export table with full remap.
     *
     * @param index Old export index to remove.
     * @param options Replacement/descendant removal policy.
     * @return Empty Status or an error describing the failure.
     */
    Status remove_export(std::uint32_t index, const RemoveExportOptions& options = {});

    /**
     * Appends one soft object path table entry.
     *
     * @param path Soft object path to append.
     * @param out_index Receives the new table index.
     * @return Empty Status or an error describing the failure.
     */
    Status add_soft_object_path(const SoftObjectPath& path, std::uint32_t& out_index);

    /**
     * Removes one soft object path and compacts/remaps typed references.
     *
     * @param index Old soft path table index.
     * @return Empty Status or an error describing the failure.
     */
    Status remove_soft_object_path(std::uint32_t index);

    /**
     * Rebuilds all DependsMap rows from final typed payload references.
     *
     * @return Empty Status or a preservation error when coverage is incomplete.
     */
    Status refresh_dependencies();

    /**
     * Sets package flags with the existing unsupported-flag policy.
     *
     * @param flags Replacement package flags.
     * @return Empty Status or an unsupported-flag error.
     */
    Status set_package_flags(std::uint32_t flags);

    /**
     * Validates structural, object-graph and provenance invariants of the candidate.
     *
     * @return Empty Status or the first validation error.
     */
    Status validate();

    /**
     * Validates and writer-preflights the candidate, then publishes it.
     *
     * Serialization is performed on the staged candidate; only after it
     * succeeds is the candidate moved into the live package.
     *
     * @param options Writer options used for preflight.
     * @return Serialized WriteResult or error (live package unchanged).
     */
    ValueResult<WriteResult> commit(const WriteOptions& options = {});

    /** Discards staged changes and restores the original staged package copy. */
    void rollback() noexcept;

  private:
    /** Rejects use after commit/rollback or an overlapping transaction lock. */
    Status check_open() const;
    /**
     * Duplicates an export together with its owned descendant chain.
     *
     * @param source_index Existing root export index.
     * @param descendants Transitive descendant indices collected from the candidate.
     * @param out_index Receives the cloned root export index.
     * @param options Name, outer and reference-remap options.
     * @return Empty Status or an error leaving the candidate unchanged.
     */
    Status duplicate_export_with_descendants(std::uint32_t source_index,
                                             const std::vector<std::uint32_t>& descendants,
                                             std::uint32_t& out_index,
                                             const DuplicateExportOptions& options);
    /** Marks this transaction closed and releases its target lock. */
    void close_transaction() noexcept;
    Package& target_;
    Package original_;
    Package candidate_;
    bool open_ = true;
    bool registered_ = false;
};

/**
 * Validates that an object flag value contains only supported persisted bits.
 *
 * Unresolved RF_Load mask bits are not invented; only the documented CDO bit
 * and zero are accepted for generic authoring.
 *
 * @param flags Candidate persisted object flags.
 * @return Empty Status or unsupported_operation error.
 */
Status validate_authorable_object_flags(std::uint32_t flags);

/**
 * Atomically refreshes DependsMap rows for a package and keeps it writable.
 *
 * Uses the transactional reconstruction path so loaded packages carry the
 * correct section-provenance state for subsequent serialization.
 *
 * @param package Package to update in place.
 * @return Empty Status or validation/writer error.
 */
Status refresh_package_dependencies(Package& package);

} // namespace libuasset
