#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "binary_io.hpp"
#include "binary_types.hpp"
#include "error.hpp"
#include "limits.hpp"
#include "versioning.hpp"

namespace libuasset {

struct NameEntry {
    FString name;
    std::uint16_t non_case_preserving_hash = 0;
    std::uint16_t case_preserving_hash = 0;
    bool has_hashes = false;

    friend bool operator==(const NameEntry& left, const NameEntry& right) = default;
};

class NameTable {
public:
    const std::vector<NameEntry>& entries() const noexcept { return entries_; }
    std::vector<NameEntry>& entries() noexcept { return entries_; }
    std::size_t size() const noexcept { return entries_.size(); }
    bool empty() const noexcept { return entries_.empty(); }

    const NameEntry* get(std::int32_t index) const noexcept;
    Status validate_reference(const NameRef& reference, const ParseLimits& limits) const;
    bool is_none(const NameRef& reference) const noexcept;
    ValueResult<std::string> resolve_utf8(const NameRef& reference) const;

    Status read(BinaryReader& reader, std::int32_t name_count, std::int32_t name_offset,
                const PackageFileVersion& versions, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics, std::uint64_t& end_offset);
    Status write(BinaryWriter& writer, const PackageFileVersion& versions) const;

private:
    std::vector<NameEntry> entries_;
};

struct ImportEntry {
    NameRef class_package;
    NameRef class_name;
    std::int32_t outer_index = 0;
    NameRef object_name;
    NameRef package_name;
    bool has_package_name = false;
    bool import_optional = false;

    friend bool operator==(const ImportEntry& left, const ImportEntry& right) = default;
};

class ImportTable {
public:
    const std::vector<ImportEntry>& entries() const noexcept { return entries_; }
    std::vector<ImportEntry>& entries() noexcept { return entries_; }
    std::size_t size() const noexcept { return entries_.size(); }
    bool empty() const noexcept { return entries_.empty(); }

    Status read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                const PackageFileVersion& versions, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics,
                std::uint64_t& end_offset);
    Status write(BinaryWriter& writer, const PackageFileVersion& versions) const;

private:
    std::vector<ImportEntry> entries_;
};

struct ExportEntry {
    std::int32_t class_index = 0;
    std::int32_t super_index = 0;
    std::int32_t template_index = 0;
    std::int32_t outer_index = 0;
    NameRef object_name;
    std::uint32_t object_flags = 0;

    std::int64_t serial_size = 0;
    std::int64_t serial_offset = 0;

    bool forced_export = false;
    bool not_for_client = false;
    bool not_for_server = false;
    bool has_package_guid = false;
    Guid package_guid;
    bool is_inherited_instance = false;
    std::uint32_t package_flags = 0;
    bool not_always_loaded_for_editor_game = false;
    bool is_asset = false;
    bool generate_public_hash = false;

    std::int32_t first_export_dependency = -1;
    std::int32_t serialization_before_serialization_dependencies = 0;
    std::int32_t create_before_serialization_dependencies = 0;
    std::int32_t serialization_before_create_dependencies = 0;
    std::int32_t create_before_create_dependencies = 0;

    bool has_script_offsets = false;
    std::int64_t script_serialization_start_offset = 0;
    std::int64_t script_serialization_end_offset = 0;

    friend bool operator==(const ExportEntry& left, const ExportEntry& right) = default;
};

class ExportTable {
public:
    const std::vector<ExportEntry>& entries() const noexcept { return entries_; }
    std::vector<ExportEntry>& entries() noexcept { return entries_; }
    std::size_t size() const noexcept { return entries_.size(); }
    bool empty() const noexcept { return entries_.empty(); }

    Status read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                const PackageFileVersion& versions, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics,
                std::uint64_t& end_offset);
    Status write(BinaryWriter& writer, const PackageFileVersion& versions) const;

private:
    std::vector<ExportEntry> entries_;
};

enum class PackageIndexKind {
    null_reference,
    local_export,
    imported_reference,
    invalid,
};

struct PackageIndexClassification {
    std::int32_t raw = 0;
    PackageIndexKind kind = PackageIndexKind::null_reference;
    std::int32_t resolved_index = -1;
    bool valid = true;
    bool unresolved_external = false;
};

PackageIndexClassification classify_package_index(std::int32_t raw_index,
                                                  std::int32_t export_count,
                                                  std::int32_t import_count) noexcept;
Status validate_package_index(std::int32_t raw_index, std::int32_t export_count,
                              std::int32_t import_count, std::string_view field,
                              std::uint64_t offset);

struct DependsMap {
    bool present = false;
    std::vector<std::vector<std::int32_t>> export_dependencies;

    Status read(BinaryReader& reader, std::int32_t export_count, std::int32_t offset,
                std::int32_t import_count, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics, std::uint64_t& end_offset);
    Status write(BinaryWriter& writer) const;
};

struct SoftObjectPath {
    enum class Variant {
        modern_direct,
        legacy_fname_fstring,
        legacy_fstring_only,
    };

    Variant variant = Variant::modern_direct;
    NameRef package_name;
    NameRef asset_name;
    FUtf8String sub_path;
    NameRef legacy_asset_path;
    FString legacy_sub_path;
    FString legacy_full_path;

    friend bool operator==(const SoftObjectPath& left, const SoftObjectPath& right) = default;
};

ValueResult<SoftObjectPath> read_soft_object_path(BinaryReader& reader, const VersionView& versions,
                                                  const NameTable& names,
                                                  const ParseLimits& limits,
                                                  Diagnostics& diagnostics);
Status write_soft_object_path(BinaryWriter& writer, const SoftObjectPath& path,
                              const VersionView& versions);

struct SoftObjectPathTable {
    std::vector<SoftObjectPath> entries;

    Status read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                const VersionView& versions, const NameTable& names, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics, std::uint64_t& end_offset);
    Status write(BinaryWriter& writer, const VersionView& versions) const;
};

} // namespace libuasset
