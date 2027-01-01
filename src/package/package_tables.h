// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <concepts>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"

namespace libuasset {

/**
 * Serialized field layout of one name table entry.
 *
 * The layout is the single authority for both preflight minimum sizes and
 * field serialization gates. Every entry begins with an FString (minimum
 * 4-byte length prefix); version >= kNameHashesSerialized appends two uint16
 * hashes.
 */
struct NameEntryLayout {
    /** Minimum serialized size of the leading FString length prefix. */
    static constexpr std::uint64_t GNameFieldMinimumSize = 4U;
    /** Serialized size of the two uint16 hash fields. */
    static constexpr std::uint64_t GHashFieldsSize = 4U;
    /** File version at which name hashes are serialized. */
    static constexpr std::int32_t GHashGate = ue4_version::kNameHashesSerialized;
    /** File version at which duplicate detection becomes case-sensitive. */
    static constexpr std::int32_t GCasePreservingGate = ue4_version::kCasePreservingName;

    /** True when name hashes are serialized. */
    bool has_hashes = false;
    /** Minimum serialized bytes of one entry. */
    std::uint64_t minimum_entry_size = GNameFieldMinimumSize;

    /**
     * Derives the layout from file versions.
     *
     * @param versions File versions controlling hash presence.
     * @return Layout for the versions.
     */
    static NameEntryLayout from(const PackageFileVersion& versions) noexcept {
        NameEntryLayout layout;
        layout.has_hashes = versions.ue4_at_least(GHashGate);
        layout.minimum_entry_size =
            GNameFieldMinimumSize + (layout.has_hashes ? GHashFieldsSize : 0U);
        return layout;
    }
};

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

    /**
     * Serializes an entry through the shared archive.
     *
     * On load, the FString is bounded by the archive limits' name character
     * limit and is followed by the hashes when the layout includes them. On
     * save the hashes are written as zeros when absent.
     *
     * @param archive Shared archive in load or save mode.
     * @return Empty Status or the first serialization error.
     */
    template <SerializationArchive Archive>
    Status serialize(Archive& archive)
        requires Archive::is_loading;
    /**
     * Serializes an entry for saving.
     *
     * @param archive Save archive.
     * @return Empty Status or the first encoding error.
     */
    template <SerializationArchive Archive>
    Status serialize(Archive& archive) const
        requires Archive::is_saving;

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
 * Serialized field layout of one import table entry.
 *
 * Authoritative for preflight minimum sizes and field gates: three NameRefs,
 * outer index, optional package name (UE4 >= kNonOuterPackageImport), and
 * optional import flag (UE5 >= kOptionalResources).
 */
struct ImportEntryLayout {
    /** Serialized size of one 32-bit field. */
    static constexpr std::uint64_t GInt32FieldSize = 4U;
    /** Serialized size of one NameRef (index and number). */
    static constexpr std::uint64_t GNameRefFieldSize = 8U;
    /** Serialized size of one bool32 field. */
    static constexpr std::uint64_t GBool32FieldSize = 4U;
    /** UE4 version at which PackageName is serialized. */
    static constexpr std::int32_t GPackageNameGate = ue4_version::kNonOuterPackageImport;
    /** UE5 version at which ImportOptional is serialized. */
    static constexpr std::int32_t GOptionalResourcesGate = ue5_version::kOptionalResources;

    /** True when PackageName is serialized. */
    bool has_package_name = false;
    /** True when ImportOptional is serialized. */
    bool has_optional_resources = false;
    /** Minimum serialized bytes of one entry. */
    std::uint64_t minimum_entry_size = 0;

    /**
     * Derives the layout from file versions.
     *
     * @param versions File versions controlling optional fields.
     * @return Layout for the versions.
     */
    static ImportEntryLayout from(const PackageFileVersion& versions) noexcept {
        ImportEntryLayout layout;
        layout.has_package_name = versions.ue4_at_least(GPackageNameGate);
        layout.has_optional_resources = versions.ue5_at_least(GOptionalResourcesGate);
        layout.minimum_entry_size = 3U * GNameRefFieldSize + GInt32FieldSize +
                                    (layout.has_package_name ? GNameRefFieldSize : 0U) +
                                    (layout.has_optional_resources ? GBool32FieldSize : 0U);
        return layout;
    }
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

    /**
     * Serializes an entry through the shared archive.
     *
     * The layout gates both fields; on load has_package_name is set when the
     * PackageName field is present and on save an absent package name falls
     * back to NameRef{}.
     *
     * @param archive Shared archive in load or save mode.
     * @param layout Shared layout derived from file versions.
     * @return Empty Status or the first serialization error.
     */
    template <SerializationArchive Archive>
    Status serialize(Archive& archive, const ImportEntryLayout& layout)
        requires Archive::is_loading;
    /**
     * Serializes an entry for saving through the shared archive.
     *
     * @param archive Save archive.
     * @param layout Shared layout derived from file versions.
     * @return Empty Status or the first encoding error.
     */
    template <SerializationArchive Archive>
    Status serialize(Archive& archive, const ImportEntryLayout& layout) const
        requires Archive::is_saving;

    friend bool operator==(const ImportEntry& left, const ImportEntry& right) = default;
};

/**
 * Serializes one import entry through the shared archive.
 *
 * @param archive Shared archive.
 * @param entry Entry to read or write.
 * @param layout Shared layout derived from file versions.
 * @return Empty Status or the first serialization error.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_import_entry(Archive& archive, Entry& entry, const ImportEntryLayout& layout)
    requires std::same_as<std::remove_cvref_t<Entry>, ImportEntry>;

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
     * @param export_count Number of exports for OuterIndex range validation.
     * @param filter_editor_only True when editor-only data filtering is active,
     *        enabling defensive filtered-save PackageName normalization.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                const PackageFileVersion& versions, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics,
                std::uint64_t& end_offset, std::int32_t export_count,
                bool filter_editor_only = false);
    /** Serializes the import table using version-dependent fields. */
    Status write(BinaryWriter& writer, const PackageFileVersion& versions) const;

  private:
    std::vector<ImportEntry> entries_;
};

/**
 * Serialized field layout of one export table entry.
 *
 * Authoritative for preflight minimum sizes and per-field presence gates;
 * defined before ExportEntry so entry serialization can use it.
 */
struct ExportEntryLayout;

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

    /**
     * Serializes an entry through the shared archive.
     *
     * @param archive Shared archive in load or save mode.
     * @param layout Shared layout derived from file versions.
     * @return Empty Status or the first serialization error.
     */
    template <SerializationArchive Archive>
    Status serialize(Archive& archive, const ExportEntryLayout& layout)
        requires Archive::is_loading;
    /**
     * Serializes an entry for saving through the shared archive.
     *
     * @param archive Save archive.
     * @param layout Shared layout derived from file versions.
     * @return Empty Status or the first encoding error.
     */
    template <SerializationArchive Archive>
    Status serialize(Archive& archive, const ExportEntryLayout& layout) const
        requires Archive::is_saving;

    friend bool operator==(const ExportEntry& left, const ExportEntry& right) = default;
};

/**
 * Serialized field layout of one export table entry.
 *
 * Authoritative for preflight minimum sizes and per-field presence gates:
 * base fields (class/super, optional template index, outer, object name,
 * object flags, 32/64-bit serial size and offset, three bool32 flags, optional
 * package guid, optional inherited flag, package flags, optional editor/cooked
 * flags, optional public hash, optional preload dependency indices, optional
 * script offsets, and a trailing validation-only object-name reference).
 */
struct ExportEntryLayout {
    /** Serialized size of one 32-bit field. */
    static constexpr std::uint64_t GInt32FieldSize = 4U;
    /** Serialized size of one 64-bit field. */
    static constexpr std::uint64_t GInt64FieldSize = 8U;
    /** Serialized size of one bool32 field. */
    static constexpr std::uint64_t GBool32FieldSize = 4U;
    /** Serialized size of one FName reference (index and number). */
    static constexpr std::uint64_t GNameRefFieldSize = 8U;
    /** Serialized size of one FGuid field. */
    static constexpr std::uint64_t GGuidFieldSize = 4U * GInt32FieldSize;
    /** Serialized size of the five preload dependency indices. */
    static constexpr std::uint64_t GPreloadDependenciesFieldSize = 5U * GInt32FieldSize;
    /** Serialized size of the script serialization start/end offsets. */
    static constexpr std::uint64_t GScriptSerializationOffsetsFieldSize = 2U * GInt64FieldSize;

    /** UE4 version at which TemplateIndex is serialized. */
    static constexpr std::int32_t GTemplateIndexGate = ue4_version::kTemplateIndex;
    /** UE4 version at which serial size/offset widen to 64 bits. */
    static constexpr std::int32_t GWideMapSizesGate = ue4_version::k64BitExportMapSizes;
    /** UE4 version at which NotAlwaysLoadedForEditorGame is serialized. */
    static constexpr std::int32_t GLoadForEditorGameGate = ue4_version::kLoadForEditorGame;
    /** UE4 version at which IsAsset is serialized. */
    static constexpr std::int32_t GCookedAssetsInEditorGate = ue4_version::kCookedAssetsInEditor;
    /** UE4 version at which the five preload dependency indices are serialized. */
    static constexpr std::int32_t GPreloadDependenciesGate = ue4_version::kPreloadDependencies;
    /** UE5 version at which the package GUID is removed. */
    static constexpr std::int32_t GRemovePackageGuidGate =
        ue5_version::kRemoveObjectExportPackageGuid;
    /** UE5 version at which IsInheritedInstance is serialized. */
    static constexpr std::int32_t GTrackIsInheritedGate =
        ue5_version::kTrackObjectExportIsInherited;
    /** UE5 version at which GeneratePublicHash is serialized. */
    static constexpr std::int32_t GOptionalResourcesGate = ue5_version::kOptionalResources;
    /** UE5 version at which script serialization offsets are serialized. */
    static constexpr std::int32_t GScriptOffsetsGate = ue5_version::kScriptSerializationOffset;

    /** True when TemplateIndex is serialized. */
    bool has_template_index = false;
    /** True when serial size and offset are 64-bit. */
    bool wide_map_sizes = false;
    /** True when the legacy package GUID is serialized. */
    bool has_package_guid = false;
    /** True when IsInheritedInstance is serialized. */
    bool has_inherited_flag = false;
    /** True when NotAlwaysLoadedForEditorGame is serialized. */
    bool has_editor_game_flag = false;
    /** True when IsAsset is serialized. */
    bool has_asset_flag = false;
    /** True when GeneratePublicHash is serialized. */
    bool has_public_hash = false;
    /** True when the preload dependency fields are serialized. */
    bool has_preload_dependencies = false;
    /** True when script serialization offsets are serialized. */
    bool has_script_offsets = false;
    /** Minimum serialized bytes of one entry, including the trailing object-name check. */
    std::uint64_t minimum_entry_size = 0;

    /**
     * Derives the layout from file versions.
     *
     * @param versions File versions controlling field layout.
     * @return Layout for the versions.
     */
    static ExportEntryLayout from(const PackageFileVersion& versions) noexcept {
        ExportEntryLayout layout;
        layout.has_template_index = versions.ue4_at_least(GTemplateIndexGate);
        layout.wide_map_sizes = versions.ue4_at_least(GWideMapSizesGate);
        layout.has_package_guid = versions.ue5 < GRemovePackageGuidGate;
        layout.has_inherited_flag = versions.ue5_at_least(GTrackIsInheritedGate);
        layout.has_editor_game_flag = versions.ue4_at_least(GLoadForEditorGameGate);
        layout.has_asset_flag = versions.ue4_at_least(GCookedAssetsInEditorGate);
        layout.has_public_hash = versions.ue5_at_least(GOptionalResourcesGate);
        layout.has_preload_dependencies = versions.ue4_at_least(GPreloadDependenciesGate);
        layout.has_script_offsets = versions.ue5_at_least(GScriptOffsetsGate);
        const std::uint64_t map_size = layout.wide_map_sizes ? GInt64FieldSize : GInt32FieldSize;
        layout.minimum_entry_size =
            3U * GInt32FieldSize + GNameRefFieldSize + GInt32FieldSize + 2U * map_size +
            3U * GBool32FieldSize + GInt32FieldSize +
            (layout.has_template_index ? GInt32FieldSize : 0U) +
            (layout.has_editor_game_flag ? GBool32FieldSize : 0U) +
            (layout.has_asset_flag ? GBool32FieldSize : 0U) +
            (layout.has_preload_dependencies ? GPreloadDependenciesFieldSize : 0U) +
            (layout.has_public_hash ? GBool32FieldSize : 0U) +
            (layout.has_inherited_flag ? GBool32FieldSize : 0U) +
            (layout.has_script_offsets ? GScriptSerializationOffsetsFieldSize : 0U) +
            (layout.has_package_guid ? GGuidFieldSize : 0U);
        return layout;
    }
};

/**
 * Serializes one export entry through the shared archive.
 *
 * @param archive Shared archive.
 * @param entry Entry to read or write.
 * @param layout Shared layout derived from file versions.
 * @return Empty Status or the first serialization error.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_export_entry(Archive& archive, Entry& entry, const ExportEntryLayout& layout)
    requires std::same_as<std::remove_cvref_t<Entry>, ExportEntry>;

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
    /** Reserves capacity for at least count export entries. */
    void reserve(std::size_t count) {
        entries_.reserve(count);
    }
    /** Returns the current reserved capacity in entries. */
    std::size_t capacity() const noexcept {
        return entries_.capacity();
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
     * @param import_count Number of imports for ClassIndex/SuperIndex/TemplateIndex/OuterIndex
     *        range validation.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                const PackageFileVersion& versions, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics,
                std::uint64_t& end_offset, std::int32_t import_count);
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

/**
 * Serializes one name entry through the shared archive.
 *
 * On load the optional max_characters bound is applied to the FString; on save
 * it is ignored and absent hashes are written as zeros.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_name_entry(Archive& archive, Entry& entry, const NameEntryLayout& layout,
                          std::size_t max_characters = 0)
    requires std::same_as<std::remove_cvref_t<Entry>, NameEntry>
{
    std::uint16_t non_case_preserving_hash = entry.non_case_preserving_hash;
    std::uint16_t case_preserving_hash = entry.case_preserving_hash;
    if constexpr (Archive::is_loading) {
        const Status name_status = archive.fstring(entry.name, max_characters);
        if (!name_status) {
            return name_status;
        }
    } else {
        (void)max_characters;
        const Status name_status = archive.fstring(entry.name);
        if (!name_status) {
            return name_status;
        }
        non_case_preserving_hash = entry.has_hashes ? entry.non_case_preserving_hash : 0U;
        case_preserving_hash = entry.has_hashes ? entry.case_preserving_hash : 0U;
    }
    if (layout.has_hashes) {
        const Status non_case_status = archive.u16(non_case_preserving_hash);
        if (!non_case_status) {
            return non_case_status;
        }
        const Status case_preserving_status = archive.u16(case_preserving_hash);
        if (!case_preserving_status) {
            return case_preserving_status;
        }
        if constexpr (Archive::is_loading) {
            entry.has_hashes = true;
            entry.non_case_preserving_hash = non_case_preserving_hash;
            entry.case_preserving_hash = case_preserving_hash;
        }
    }
    return {};
}

template <SerializationArchive Archive>
Status NameEntry::serialize(Archive& archive)
    requires Archive::is_loading
{
    return archive_name_entry(archive, *this, NameEntryLayout::from(*archive.file_versions()),
                              archive.limits().max_name_characters);
}

template <SerializationArchive Archive>
Status NameEntry::serialize(Archive& archive) const
    requires Archive::is_saving
{
    return archive_name_entry(archive, *this, NameEntryLayout::from(*archive.file_versions()));
}

/**
 * Serializes one import entry through the shared archive.
 *
 * The field order is defined once; only the load-side has_package_name flag
 * and the save-side absent-package-name fallback use directional hooks.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_import_entry(Archive& archive, Entry& entry, const ImportEntryLayout& layout)
    requires std::same_as<std::remove_cvref_t<Entry>, ImportEntry>
{
    const Status class_package_status = archive.name_ref(entry.class_package);
    if (!class_package_status) {
        return class_package_status;
    }
    const Status class_name_status = archive.name_ref(entry.class_name);
    if (!class_name_status) {
        return class_name_status;
    }
    const Status outer_status = archive.i32(entry.outer_index);
    if (!outer_status) {
        return outer_status;
    }
    const Status object_name_status = archive.name_ref(entry.object_name);
    if (!object_name_status) {
        return object_name_status;
    }
    if (layout.has_package_name) {
        if constexpr (Archive::is_loading) {
            entry.has_package_name = true;
        }
        NameRef package_name = entry.has_package_name ? entry.package_name : NameRef{};
        const Status package_name_status = archive.name_ref(package_name);
        if (!package_name_status) {
            return package_name_status;
        }
        if constexpr (Archive::is_loading) {
            entry.package_name = package_name;
        }
    }
    if (layout.has_optional_resources) {
        return archive.bool32(entry.import_optional);
    }
    return {};
}

template <SerializationArchive Archive>
Status ImportEntry::serialize(Archive& archive, const ImportEntryLayout& layout)
    requires Archive::is_loading
{
    return archive_import_entry(archive, *this, layout);
}

template <SerializationArchive Archive>
Status ImportEntry::serialize(Archive& archive, const ImportEntryLayout& layout) const
    requires Archive::is_saving
{
    return archive_import_entry(archive, *this, layout);
}

/**
 * Serializes one export entry through the shared archive.
 *
 * The field order and gates are defined once. Only the legacy 32-bit size and
 * offset narrowing (load sign extension vs save overflow rejection), the
 * load-only presence flags and the save-only zero GUID fallback use narrow
 * directional branches.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_export_entry(Archive& archive, Entry& entry, const ExportEntryLayout& layout)
    requires std::same_as<std::remove_cvref_t<Entry>, ExportEntry>
{
    const Status class_status = archive.i32(entry.class_index);
    if (!class_status) {
        return class_status;
    }
    const Status super_status = archive.i32(entry.super_index);
    if (!super_status) {
        return super_status;
    }
    if (layout.has_template_index) {
        const Status template_status = archive.i32(entry.template_index);
        if (!template_status) {
            return template_status;
        }
    }
    const Status outer_status = archive.i32(entry.outer_index);
    if (!outer_status) {
        return outer_status;
    }
    const Status object_name_status = archive.name_ref(entry.object_name);
    if (!object_name_status) {
        return object_name_status;
    }
    const Status flags_status = archive.u32(entry.object_flags);
    if (!flags_status) {
        return flags_status;
    }
    if (layout.wide_map_sizes) {
        const Status size_status = archive.i64(entry.serial_size);
        if (!size_status) {
            return size_status;
        }
        const Status offset_status = archive.i64(entry.serial_offset);
        if (!offset_status) {
            return offset_status;
        }
    } else if constexpr (Archive::is_loading) {
        std::int32_t size32 = 0;
        std::int32_t offset32 = 0;
        const Status size_status = archive.i32(size32);
        if (!size_status) {
            return size_status;
        }
        const Status offset_status = archive.i32(offset32);
        if (!offset_status) {
            return offset_status;
        }
        entry.serial_size = size32;
        entry.serial_offset = offset32;
    } else {
        if (entry.serial_size < std::numeric_limits<std::int32_t>::min() ||
            entry.serial_size > std::numeric_limits<std::int32_t>::max() ||
            entry.serial_offset < std::numeric_limits<std::int32_t>::min() ||
            entry.serial_offset > std::numeric_limits<std::int32_t>::max()) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "Export serial size/offset does not fit legacy 32-bit fields", "export-table"));
        }
        const Status size_status = archive.i32(static_cast<std::int32_t>(entry.serial_size));
        if (!size_status) {
            return size_status;
        }
        const Status offset_status = archive.i32(static_cast<std::int32_t>(entry.serial_offset));
        if (!offset_status) {
            return offset_status;
        }
    }
    const Status forced_status = archive.bool32(entry.forced_export);
    if (!forced_status) {
        return forced_status;
    }
    const Status client_status = archive.bool32(entry.not_for_client);
    if (!client_status) {
        return client_status;
    }
    const Status server_status = archive.bool32(entry.not_for_server);
    if (!server_status) {
        return server_status;
    }
    if (layout.has_package_guid) {
        if constexpr (Archive::is_loading) {
            entry.has_package_guid = true;
        }
        Guid package_guid = entry.has_package_guid ? entry.package_guid : Guid{};
        const Status guid_status = archive.guid(package_guid);
        if (!guid_status) {
            return guid_status;
        }
        if constexpr (Archive::is_loading) {
            entry.package_guid = package_guid;
        }
    }
    if (layout.has_inherited_flag) {
        const Status inherited_status = archive.bool32(entry.is_inherited_instance);
        if (!inherited_status) {
            return inherited_status;
        }
    }
    const Status package_flags_status = archive.u32(entry.package_flags);
    if (!package_flags_status) {
        return package_flags_status;
    }
    if (layout.has_editor_game_flag) {
        const Status editor_status = archive.bool32(entry.not_always_loaded_for_editor_game);
        if (!editor_status) {
            return editor_status;
        }
    }
    if (layout.has_asset_flag) {
        const Status asset_status = archive.bool32(entry.is_asset);
        if (!asset_status) {
            return asset_status;
        }
    }
    if (layout.has_public_hash) {
        const Status hash_status = archive.bool32(entry.generate_public_hash);
        if (!hash_status) {
            return hash_status;
        }
    }
    if (layout.has_preload_dependencies) {
        const Status first_status = archive.i32(entry.first_export_dependency);
        if (!first_status) {
            return first_status;
        }
        const Status before_serialization_status =
            archive.i32(entry.serialization_before_serialization_dependencies);
        if (!before_serialization_status) {
            return before_serialization_status;
        }
        const Status create_before_serialization_status =
            archive.i32(entry.create_before_serialization_dependencies);
        if (!create_before_serialization_status) {
            return create_before_serialization_status;
        }
        const Status serialization_before_create_status =
            archive.i32(entry.serialization_before_create_dependencies);
        if (!serialization_before_create_status) {
            return serialization_before_create_status;
        }
        const Status create_before_create_status =
            archive.i32(entry.create_before_create_dependencies);
        if (!create_before_create_status) {
            return create_before_create_status;
        }
    }
    if (layout.has_script_offsets) {
        if constexpr (Archive::is_loading) {
            entry.has_script_offsets = true;
        }
        const Status start_status = archive.i64(entry.script_serialization_start_offset);
        if (!start_status) {
            return start_status;
        }
        return archive.i64(entry.script_serialization_end_offset);
    }
    return {};
}

template <SerializationArchive Archive>
Status ExportEntry::serialize(Archive& archive, const ExportEntryLayout& layout)
    requires Archive::is_loading
{
    return archive_export_entry(archive, *this, layout);
}

template <SerializationArchive Archive>
Status ExportEntry::serialize(Archive& archive, const ExportEntryLayout& layout) const
    requires Archive::is_saving
{
    return archive_export_entry(archive, *this, layout);
}

} // namespace libuasset
