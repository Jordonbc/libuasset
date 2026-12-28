// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

namespace libuasset {

/**
 * Single entry of the package Name table.
 */
struct NameEntry {
    /** Serialized FString name text. */
    FString name;
    /** Non-case-preserving hash when has_hashes is true. */
    std::uint16_t non_case_preserving_hash = 0;
    /** Case-preserving hash when has_hashes is true. */
    std::uint16_t case_preserving_hash = 0;
    /** True when the name hashes were present in the source. */
    bool has_hashes = false;

    friend bool operator==(const NameEntry& left, const NameEntry& right) = default;
};

/**
 * Builds the duplicate-detection key for the package name comparison rules.
 *
 * @param text Decoded UTF-8 name text.
 * @param case_preserving True for exact comparison (UE4 >= 400); false for
 *        ASCII case-insensitive comparison.
 * @return Comparison key derived from text without changing stored names.
 */
std::string name_table_duplicate_key(const std::string& text, bool case_preserving);

/**
 * Package FName table with lookup and validation helpers.
 */
class NameTable {
  public:
    /** Iterator over name entries. */
    using iterator = std::vector<NameEntry>::iterator;
    /** Const iterator over name entries. */
    using const_iterator = std::vector<NameEntry>::const_iterator;

    /** Returns the number of entries. */
    std::size_t size() const noexcept {
        return entries_.size();
    }
    /** Returns true when the table is empty. */
    bool empty() const noexcept {
        return entries_.empty();
    }
    /** Returns the name entry at index. */
    const NameEntry& operator[](std::size_t index) const noexcept {
        return entries_[index];
    }
    /** Returns mutable access to the name entry at index. */
    NameEntry& operator[](std::size_t index) noexcept {
        return entries_[index];
    }
    /** Returns an iterator to the first entry. */
    iterator begin() noexcept {
        return entries_.begin();
    }
    /** Returns an iterator past the last entry. */
    iterator end() noexcept {
        return entries_.end();
    }
    /** Returns a const iterator to the first entry. */
    const_iterator begin() const noexcept {
        return entries_.begin();
    }
    /** Returns a const iterator past the last entry. */
    const_iterator end() const noexcept {
        return entries_.end();
    }
    /** Appends a name entry. */
    void push_back(NameEntry entry) {
        entries_.push_back(std::move(entry));
    }
    /** Removes all name entries. */
    void clear() noexcept {
        entries_.clear();
    }
    /** Resizes the name entry list. */
    void resize(std::size_t count) {
        entries_.resize(count);
    }
    /** Moves the name entries out of the table. */
    std::vector<NameEntry> take_entries() noexcept {
        return std::move(entries_);
    }
    /** Compares name tables by entries. */
    bool operator==(const NameTable& other) const = default;

    /**
     * Returns the entry at index, or nullptr when index is invalid.
     *
     * @param index Zero-based name index.
     */
    const NameEntry* get(std::int32_t index) const noexcept;
    /**
     * Returns true when index refers to an existing name entry.
     *
     * @param index Zero-based name index.
     * @return True when index is non-negative and below the entry count.
     */
    bool is_valid_index(std::int32_t index) const noexcept;
    /**
     * Validates that a NameRef index refers to an existing entry.
     *
     * @param reference Name reference to validate.
     * @param limits Parsing limits (currently unused).
     * @return Empty Status when valid, or malformed_structure error.
     */
    Status validate_reference(const NameRef& reference, const ParseLimits& limits) const;
    /**
     * Returns true when reference resolves to the conventional "None" name
     * with number 0.
     *
     * @param reference Name reference to test.
     */
    bool is_none(const NameRef& reference) const noexcept;
    /**
     * Resolves a name reference to UTF-8, appending "_<number>" when nonzero.
     *
     * @param reference Name reference to resolve.
     * @return Resolved text or malformed_structure error when out of range.
     */
    ValueResult<std::string> resolve_utf8(const NameRef& reference) const;

    /**
     * Parses the name table at name_offset within the header limit.
     *
     * @param reader Reader positioned over the package buffer.
     * @param name_count Entry count from the summary.
     * @param name_offset Table file offset from the summary.
     * @param versions Versions controlling hash fields.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal observations.
     * @param end_offset Receives the table end offset.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t name_count, std::int32_t name_offset,
                const PackageFileVersion& versions, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics, std::uint64_t& end_offset);
    /**
     * Serializes the name table using version-dependent hash rules.
     */
    Status write(BinaryWriter& writer, const PackageFileVersion& versions) const;

  private:
    std::vector<NameEntry> entries_;
};

/**
 * Package import table entry.
 */
struct ImportEntry {
    /** Class package name. */
    NameRef class_package;
    /** Class name. */
    NameRef class_name;
    /** Outer object package index; 0 for none, negative for imports. */
    std::int32_t outer_index = 0;
    /** Object name. */
    NameRef object_name;
    /** Package name when has_package_name is true. */
    NameRef package_name;
    /** True when package_name is serialized. */
    bool has_package_name = false;
    /** True when the import is optional. */
    bool import_optional = false;

    friend bool operator==(const ImportEntry& left, const ImportEntry& right) = default;
};

/**
 * Package import table with parsing and serialization.
 */
class ImportTable {
  public:
    /** Iterator over import entries. */
    using iterator = std::vector<ImportEntry>::iterator;
    /** Const iterator over import entries. */
    using const_iterator = std::vector<ImportEntry>::const_iterator;

    /** Returns the number of import entries. */
    std::size_t size() const noexcept {
        return entries_.size();
    }
    /** Returns true when the import table is empty. */
    bool empty() const noexcept {
        return entries_.empty();
    }
    /** Returns the import entry at index. */
    const ImportEntry& operator[](std::size_t index) const noexcept {
        return entries_[index];
    }
    /** Returns mutable access to the import entry at index. */
    ImportEntry& operator[](std::size_t index) noexcept {
        return entries_[index];
    }
    /** Returns an iterator to the first entry. */
    iterator begin() noexcept {
        return entries_.begin();
    }
    /** Returns an iterator past the last entry. */
    iterator end() noexcept {
        return entries_.end();
    }
    /** Returns a const iterator to the first entry. */
    const_iterator begin() const noexcept {
        return entries_.begin();
    }
    /** Returns a const iterator past the last entry. */
    const_iterator end() const noexcept {
        return entries_.end();
    }
    /** Appends an import entry. */
    void push_back(ImportEntry entry) {
        entries_.push_back(std::move(entry));
    }
    /** Removes all import entries. */
    void clear() noexcept {
        entries_.clear();
    }
    /** Resizes the import entry list. */
    void resize(std::size_t count) {
        entries_.resize(count);
    }
    /** Removes the last import entry. */
    void pop_back() noexcept {
        entries_.pop_back();
    }
    /** Moves the import entries out of the table. */
    std::vector<ImportEntry> take_entries() noexcept {
        return std::move(entries_);
    }
    /** Compares import tables by entries. */
    bool operator==(const ImportTable& other) const = default;

    /**
     * Parses the import table at offset within the header limit.
     *
     * @param reader Reader positioned over the package buffer.
     * @param count Import count from the summary.
     * @param offset Import table file offset from the summary.
     * @param versions Versions controlling optional fields.
     * @param names Name table used to validate references.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal observations.
     * @param end_offset Receives the table end offset.
     * @param filter_editor_only True when editor-only data filtering is active,
     *        enabling defensive filtered-save PackageName normalization.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                const PackageFileVersion& versions, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics,
                std::uint64_t& end_offset, bool filter_editor_only = false);
    /** Serializes the import table using version-dependent fields. */
    Status write(BinaryWriter& writer, const PackageFileVersion& versions) const;

  private:
    std::vector<ImportEntry> entries_;
};

/**
 * Package export table entry.
 */
struct ExportEntry {
    /** Class object package index. */
    std::int32_t class_index = 0;
    /** Super object package index. */
    std::int32_t super_index = 0;
    /** Template object package index. */
    std::int32_t template_index = 0;
    /** Outer object package index. */
    std::int32_t outer_index = 0;
    /** Object name. */
    NameRef object_name;
    /** Raw object flags. */
    std::uint32_t object_flags = 0;

    /** Serialized payload size in bytes. */
    std::int64_t serial_size = 0;
    /** Serialized payload file offset. */
    std::int64_t serial_offset = 0;

    /** True when the export is forced. */
    bool forced_export = false;
    /** True when the export is not for client. */
    bool not_for_client = false;
    /** True when the export is not for server. */
    bool not_for_server = false;
    /** True when package_guid is serialized. */
    bool has_package_guid = false;
    /** Package GUID for older package versions. */
    Guid package_guid;
    /** True when the export is an inherited instance. */
    bool is_inherited_instance = false;
    /** Export-level package flags. */
    std::uint32_t package_flags = 0;
    /** True when not always loaded for editor game. */
    bool not_always_loaded_for_editor_game = false;
    /** True when the export is an asset. */
    bool is_asset = false;
    /** True when a public hash should be generated. */
    bool generate_public_hash = false;

    /** First export dependency index, or negative when none. */
    std::int32_t first_export_dependency = -1;
    /** Count of serialization-before-serialization dependencies. */
    std::int32_t serialization_before_serialization_dependencies = 0;
    /** Count of create-before-serialization dependencies. */
    std::int32_t create_before_serialization_dependencies = 0;
    /** Count of serialization-before-create dependencies. */
    std::int32_t serialization_before_create_dependencies = 0;
    /** Count of create-before-create dependencies. */
    std::int32_t create_before_create_dependencies = 0;

    /** True when script serialization offsets are present. */
    bool has_script_offsets = false;
    /** Script serialization start offset within the payload. */
    std::int64_t script_serialization_start_offset = 0;
    /** Script serialization end offset within the payload. */
    std::int64_t script_serialization_end_offset = 0;

    friend bool operator==(const ExportEntry& left, const ExportEntry& right) = default;
};

/**
 * Package export table with parsing and serialization.
 */
class ExportTable {
  public:
    /** Iterator over export entries. */
    using iterator = std::vector<ExportEntry>::iterator;
    /** Const iterator over export entries. */
    using const_iterator = std::vector<ExportEntry>::const_iterator;

    /** Returns the number of export entries. */
    std::size_t size() const noexcept {
        return entries_.size();
    }
    /** Returns true when the export table is empty. */
    bool empty() const noexcept {
        return entries_.empty();
    }
    /** Returns the export entry at index. */
    const ExportEntry& operator[](std::size_t index) const noexcept {
        return entries_[index];
    }
    /** Returns mutable access to the export entry at index. */
    ExportEntry& operator[](std::size_t index) noexcept {
        return entries_[index];
    }
    /** Returns an iterator to the first entry. */
    iterator begin() noexcept {
        return entries_.begin();
    }
    /** Returns an iterator past the last entry. */
    iterator end() noexcept {
        return entries_.end();
    }
    /** Returns a const iterator to the first entry. */
    const_iterator begin() const noexcept {
        return entries_.begin();
    }
    /** Returns a const iterator past the last entry. */
    const_iterator end() const noexcept {
        return entries_.end();
    }
    /** Appends an export entry. */
    void push_back(ExportEntry entry) {
        entries_.push_back(std::move(entry));
    }
    /** Removes the last export entry. */
    void pop_back() noexcept {
        entries_.pop_back();
    }
    /** Removes all export entries. */
    void clear() noexcept {
        entries_.clear();
    }
    /** Resizes the export entry list. */
    void resize(std::size_t count) {
        entries_.resize(count);
    }
    /** Replaces all export entries. */
    void replace_entries(std::vector<ExportEntry> entries) {
        entries_ = std::move(entries);
    }
    /** Moves the export entries out of the table. */
    std::vector<ExportEntry> take_entries() noexcept {
        return std::move(entries_);
    }
    /** Compares export tables by entries. */
    bool operator==(const ExportTable& other) const = default;

    /**
     * Parses the export table at offset within the header limit.
     *
     * @param reader Reader positioned over the package buffer.
     * @param count Export count from the summary.
     * @param offset Export table file offset from the summary.
     * @param versions Versions controlling field layout.
     * @param names Name table used to validate references.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal observations.
     * @param end_offset Receives the table end offset.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                const PackageFileVersion& versions, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics,
                std::uint64_t& end_offset);
    /** Serializes the export table using version-dependent fields. */
    Status write(BinaryWriter& writer, const PackageFileVersion& versions) const;

  private:
    std::vector<ExportEntry> entries_;
};

/**
 * Classification of a raw package-index value.
 */
enum class PackageIndexKind {
    /** Raw value 0 (null reference). */
    null_reference,
    /** Positive value resolving to an export table index. */
    local_export,
    /** Negative value resolving to an import table index. */
    imported_reference,
    /** Value outside the available export/import tables. */
    invalid,
};

/**
 * Result of classifying a raw package index.
 */
struct PackageIndexClassification {
    /** Original raw package index. */
    std::int32_t raw = 0;
    /** Classified kind. */
    PackageIndexKind kind = PackageIndexKind::null_reference;
    /** Resolved export/import table index, or -1 when none. */
    std::int32_t resolved_index = -1;
    /** True when the raw index is valid (null or in table range). */
    bool valid = true;
    /** True for imported references (external package context). */
    bool unresolved_external = false;
};

/**
 * Classifies a raw package index against export/import table sizes.
 *
 * Positive raw values map to export index raw-1; negative values map to import
 * index -raw-1; zero is the null reference.
 *
 * @param raw_index Raw package index value.
 * @param export_count Number of exports.
 * @param import_count Number of imports.
 * @return Classification result; valid is false when out of range.
 */
PackageIndexClassification classify_package_index(std::int32_t raw_index, std::int32_t export_count,
                                                  std::int32_t import_count) noexcept;
/**
 * Validates a package index and returns a descriptive structural error when
 * out of range.
 *
 * @param raw_index Raw package index to validate.
 * @param export_count Number of exports.
 * @param import_count Number of imports.
 * @param field Logical field name used in the error message.
 * @param offset Byte offset associated with the field.
 * @return Empty Status when valid, or malformed_structure error.
 */
Status validate_package_index(std::int32_t raw_index, std::int32_t export_count,
                              std::int32_t import_count, std::string_view field,
                              std::uint64_t offset);

/**
 * Map of per-export package dependency lists.
 */
struct DependsMap {
    /** True when the depends map is present. */
    bool present = false;
    /** One raw package-index dependency list per export. */
    std::vector<std::vector<std::int32_t>> export_dependencies;

    /**
     * Parses the depends map.
     *
     * @param reader Reader positioned over the package buffer.
     * @param export_count Number of exports.
     * @param offset Depends map file offset from the summary.
     * @param import_count Number of imports for index validation.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal observations.
     * @param end_offset Receives the section end offset.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t export_count, std::int32_t offset,
                std::int32_t import_count, std::uint64_t header_limit, const ParseLimits& limits,
                Diagnostics& diagnostics, std::uint64_t& end_offset);
    /** Serializes the depends map. */
    Status write(BinaryWriter& writer) const;
};

/**
 * Soft object path encoded in one of several version-dependent forms.
 */
struct SoftObjectPath {
    /**
     * Serialized variant of the soft object path.
     */
    enum class Variant {
        /** Modern representation using package and asset FNames plus UTF-8 sub-path. */
        modern_direct,
        /** Legacy representation using asset-path FName plus FString sub-path. */
        legacy_fname_fstring,
        /** Legacy representation storing only a full-path FString. */
        legacy_fstring_only,
    };

    /** Encoding variant of this path. */
    Variant variant = Variant::modern_direct;
    /** Package name FName (modern variant). */
    NameRef package_name;
    /** Asset name FName (modern variant). */
    NameRef asset_name;
    /** UTF-8 sub-path (modern variant). */
    FUtf8String sub_path;
    /**
     * Original serialized subpath field bytes for pre-Utf8SubPaths modern
     * paths, including the length prefix; empty for current UTF-8 paths.
     */
    std::vector<std::uint8_t> legacy_raw_sub_path_wire;
    /** Legacy asset path FName (legacy_fname_fstring variant). */
    NameRef legacy_asset_path;
    /** Legacy sub-path string (legacy_fname_fstring variant). */
    FString legacy_sub_path;
    /** Legacy full path string (legacy_fstring_only variant). */
    FString legacy_full_path;

    friend bool operator==(const SoftObjectPath& left, const SoftObjectPath& right) = default;
};

/**
 * Parses a soft object path from a reader.
 *
 * @param reader Reader positioned at the path encoding.
 * @param versions Versions controlling the variant.
 * @param names Name table used to validate name references.
 * @param limits Parsing limits.
 * @param diagnostics Receives non-fatal observations.
 * @return Parsed path or Error describing the failure.
 */
ValueResult<SoftObjectPath> read_soft_object_path(BinaryReader& reader, const VersionView& versions,
                                                  const NameTable& names, const ParseLimits& limits,
                                                  Diagnostics& diagnostics);
/**
 * Serializes a soft object path using the variant selected by versions.
 */
Status write_soft_object_path(BinaryWriter& writer, const SoftObjectPath& path,
                              const VersionView& versions);

/**
 * Soft object path table of a package.
 */
struct SoftObjectPathTable {
    /** Parsed soft object path entries. */
    std::vector<SoftObjectPath> entries;

    /**
     * Parses the soft object path table.
     *
     * @param reader Reader positioned over the package buffer.
     * @param count Entry count from the summary.
     * @param offset Table file offset from the summary.
     * @param versions Versions controlling path encoding.
     * @param names Name table used to validate references.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal observations.
     * @param end_offset Receives the table end offset.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                const VersionView& versions, const NameTable& names, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics, std::uint64_t& end_offset);
    /** Serializes the soft object path table. */
    Status write(BinaryWriter& writer, const VersionView& versions) const;
};

} // namespace libuasset
