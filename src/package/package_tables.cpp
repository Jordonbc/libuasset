// SPDX-License-Identifier: MPL-2.0

#include "package/package_tables.h"

#include "format/section_util.h"

#include <algorithm>
#include <limits>
#include <map>

namespace libuasset {

namespace {

/** Length of the literal None name. */
constexpr std::size_t kNoneStringLength = 4U;

/** Serialized size of one 32-bit field. */
constexpr std::uint64_t kInt32FieldSize = 4U;

/** Serialized size of one 64-bit field. */
constexpr std::uint64_t kInt64FieldSize = 8U;

/** Serialized size of one bool32 field. */
constexpr std::uint64_t kBool32FieldSize = 4U;

/** Serialized size of one FName reference (index and number). */
constexpr std::uint64_t kNameRefFieldSize = 8U;

/** Serialized size of one FGuid field. */
constexpr std::uint64_t kGuidFieldSize = 4U * kInt32FieldSize;

/** Serialized size of the five preload dependency indices. */
constexpr std::uint64_t kPreloadDependenciesFieldSize = 5U * kInt32FieldSize;

/** Serialized size of the script serialization start/end offsets. */
constexpr std::uint64_t kScriptSerializationOffsetsFieldSize = 2U * kInt64FieldSize;

/** Minimum bytes required before reading a name table entry. */
constexpr std::uint64_t kNameEntryMinimumSize = 4U;

/** Serialized size of the two name hash fields when present. */
constexpr std::uint64_t kNameHashesFieldSize = 4U;

/** Package index bias converting zero-based array indices to package indices. */
constexpr std::int64_t kPackageIndexBias = 1;

/** ASCII uppercase range and lowercase offset for legacy name comparison. */
constexpr char kAsciiUpperA = 'A';
constexpr char kAsciiUpperZ = 'Z';
constexpr char kAsciiCaseDelta = static_cast<char>('a' - 'A');

/** Legacy UTF-16 code unit that terminates decoded strings for compatibility. */
constexpr char16_t kLegacyUtf16Terminator = 0xFFFFU;

/** Largest code unit that decodes to one ASCII byte. */
constexpr char16_t kMaxAsciiUnit = 0x7FU;

/** Folds one ASCII byte to lowercase without locale dependence or allocation. */
char fold_ascii_lower(char value) noexcept {
    if (value >= kAsciiUpperA && value <= kAsciiUpperZ) {
        return static_cast<char>(value + kAsciiCaseDelta);
    }
    return value;
}

/** Builds the duplicate-detection key for the package's name comparison rules. */
std::string name_duplicate_key(const std::string& text, bool case_preserving) {
    std::string key = text;
    if (case_preserving) {
        return key;
    }
    for (char& character : key) {
        character = fold_ascii_lower(character);
    }
    return key;
}

/**
 * Returns true when the stored FString units spell "None" case-insensitively.
 *
 * Compares storage units directly so the check neither allocates nor throws,
 * making it safe in noexcept contexts. The UTF-16 path mirrors to_utf8()
 * decoding semantics: units after a legacy U+FFFF terminator are ignored, and
 * non-ASCII or malformed surrogate units cannot match the ASCII target.
 */
bool is_none_string(const FString& value) noexcept {
    static constexpr char kNone[] = "None";
    if (value.encoding == FString::Encoding::utf16) {
        std::size_t matched = 0U;
        for (char16_t unit : value.utf16) {
            if (unit == kLegacyUtf16Terminator) {
                break;
            }
            if (unit > kMaxAsciiUnit || matched >= kNoneStringLength) {
                return false;
            }
            if (fold_ascii_lower(static_cast<char>(unit)) != fold_ascii_lower(kNone[matched])) {
                return false;
            }
            ++matched;
        }
        return matched == kNoneStringLength;
    }
    if (value.ansi.size() != kNoneStringLength) {
        return false;
    }
    for (std::size_t index = 0U; index < kNoneStringLength; ++index) {
        if (fold_ascii_lower(value.ansi[index]) != fold_ascii_lower(kNone[index])) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string name_table_duplicate_key(const std::string& text, bool case_preserving) {
    return name_duplicate_key(text, case_preserving);
}

const NameEntry* NameTable::get(std::int32_t index) const noexcept {
    if (index < 0 || static_cast<std::size_t>(index) >= entries_.size()) {
        return nullptr;
    }
    return &entries_[static_cast<std::size_t>(index)];
}

Status NameTable::validate_reference(const NameRef& reference, const ParseLimits& limits) const {
    (void)limits;
    if (reference.index < 0 || static_cast<std::size_t>(reference.index) >= entries_.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "FName index " + std::to_string(reference.index) +
                                              " is outside name table of " +
                                              std::to_string(entries_.size()) + " entries",
                                          "name-table"));
    }
    return {};
}

bool NameTable::is_none(const NameRef& reference) const noexcept {
    const NameEntry* entry = get(reference.index);
    if (entry == nullptr) {
        return false;
    }
    return reference.number == 0 && is_none_string(entry->name);
}

ValueResult<std::string> NameTable::resolve_utf8(const NameRef& reference) const {
    const NameEntry* entry = get(reference.index);
    if (entry == nullptr) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "FName index " + std::to_string(reference.index) + " is out of range", "name-table"));
    }
    std::string text = entry->name.to_utf8();
    if (reference.number != 0) {
        text.push_back('_');
        text += std::to_string(reference.number);
    }
    return text;
}

Status NameTable::read(BinaryReader& reader, std::int32_t name_count, std::int32_t name_offset,
                       const PackageFileVersion& versions, std::uint64_t header_limit,
                       const ParseLimits& limits, Diagnostics& diagnostics,
                       std::uint64_t& end_offset) {
    if (name_count < 0) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure, "NameCount is negative", "name-table"));
    }
    if (static_cast<std::uint64_t>(name_count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "NameCount exceeds configured limit", "name-table"));
    }
    if (name_count == 0) {
        entries_.clear();
        end_offset = static_cast<std::uint64_t>(name_offset);
        return {};
    }
    if (name_offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero NameCount has zero/negative NameOffset",
                                          "name-table"));
    }
    BinaryReader table_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(name_offset), header_limit,
                           "name-table", kNameEntryMinimumSize, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    const bool has_hashes = versions.ue4_at_least(ue4_version::kNameHashesSerialized);
    const std::uint64_t minimum_entry_size =
        kNameEntryMinimumSize + (has_hashes ? kNameHashesFieldSize : 0U);
    if (static_cast<std::uint64_t>(name_count) > table_reader.remaining() / minimum_entry_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Name table count exceeds remaining input", "name-table",
                                          table_reader.position()));
    }
    const bool case_preserving = versions.ue4_at_least(ue4_version::kCasePreservingName);
    std::vector<NameEntry> parsed_entries;
    parsed_entries.reserve(static_cast<std::size_t>(name_count));
    Diagnostics parsed_diagnostics;
    std::map<std::string, std::int32_t> seen_names;
    for (std::int32_t index = 0; index < name_count; ++index) {
        NameEntry entry;
        ValueResult<FString> name = table_reader.read_fstring(limits, limits.max_name_characters);
        if (!name) {
            return std::unexpected(name.error());
        }
        entry.name = std::move(*name);
        // Specifications/05-Name-Table.md section 2.3: duplicate detection
        // follows the stored case-preserving name comparison rule. Entries are
        // still accepted and resolve to distinct indices.
        const std::string text = entry.name.to_utf8();
        const std::string duplicate_key = name_table_duplicate_key(text, case_preserving);
        const std::map<std::string, std::int32_t>::const_iterator existing =
            seen_names.find(duplicate_key);
        if (existing != seen_names.end()) {
            parsed_diagnostics.warning(ErrorCategory::none,
                                       "Duplicate name table entry '" + text + "' at index " +
                                           std::to_string(index) + " (first at index " +
                                           std::to_string(existing->second) + ")",
                                       "name-table");
        } else {
            seen_names.emplace(duplicate_key, index);
        }
        if (has_hashes) {
            entry.has_hashes = true;
            Status status = table_reader.read_u16(entry.non_case_preserving_hash);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = table_reader.read_u16(entry.case_preserving_hash);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        parsed_entries.push_back(std::move(entry));
    }
    end_offset = static_cast<std::uint64_t>(name_offset) + table_reader.position();
    if (name_count > 0 && !is_none_string(parsed_entries[0].name)) {
        parsed_diagnostics.info("Name table entry 0 is not 'None' (allowed but unusual)",
                                "name-table");
    }
    entries_ = std::move(parsed_entries);
    diagnostics.merge(parsed_diagnostics);
    return {};
}

Status NameTable::write(BinaryWriter& writer, const PackageFileVersion& versions) const {
    const bool has_hashes = versions.ue4_at_least(ue4_version::kNameHashesSerialized);
    for (const NameEntry& entry : entries_) {
        const Status name_status = writer.write_fstring(entry.name);
        if (!name_status) {
            return name_status;
        }
        if (has_hashes) {
            const std::uint16_t non_case = entry.has_hashes ? entry.non_case_preserving_hash : 0U;
            const std::uint16_t case_preserving =
                entry.has_hashes ? entry.case_preserving_hash : 0U;
            writer.write_u16(non_case);
            writer.write_u16(case_preserving);
        }
    }
    return {};
}

Status ImportTable::read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                         const PackageFileVersion& versions, const NameTable& names,
                         std::uint64_t header_limit, const ParseLimits& limits,
                         Diagnostics& diagnostics, std::uint64_t& end_offset,
                         bool filter_editor_only) {
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ImportCount is negative", "import-table"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ImportCount exceeds configured limit", "import-table"));
    }
    if (count == 0) {
        entries_.clear();
        end_offset = static_cast<std::uint64_t>(offset);
        return {};
    }
    if (offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero ImportCount has zero/negative ImportOffset",
                                          "import-table"));
    }
    std::uint64_t min_entry_size =
        kNameRefFieldSize + kNameRefFieldSize + kInt32FieldSize + kNameRefFieldSize;
    if (versions.ue4_at_least(ue4_version::kNonOuterPackageImport)) {
        min_entry_size += kNameRefFieldSize;
    }
    if (versions.ue5_at_least(ue5_version::kOptionalResources)) {
        min_entry_size += kBool32FieldSize;
    }
    BinaryReader table_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(offset), header_limit, "import-table",
                           static_cast<std::uint64_t>(count) * min_entry_size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::vector<ImportEntry> parsed_entries;
    parsed_entries.reserve(static_cast<std::size_t>(count));
    Diagnostics parsed_diagnostics;
    for (std::int32_t index = 0; index < count; ++index) {
        ImportEntry entry;
        Status status = table_reader.read_name_ref(entry.class_package);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = table_reader.read_name_ref(entry.class_name);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = table_reader.read_i32(entry.outer_index);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = table_reader.read_name_ref(entry.object_name);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (versions.ue4_at_least(ue4_version::kNonOuterPackageImport)) {
            entry.has_package_name = true;
            status = table_reader.read_name_ref(entry.package_name);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if (versions.ue5_at_least(ue5_version::kOptionalResources)) {
            status = table_reader.read_bool32(entry.import_optional);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        status = names.validate_reference(entry.class_package, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = names.validate_reference(entry.class_name, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = names.validate_reference(entry.object_name, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (entry.has_package_name) {
            status = names.validate_reference(entry.package_name, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (entry.package_name == entry.object_name) {
                // Specifications/06-Import-Table.md section 3.2: a filtered save
                // may substitute ObjectName for a None PackageName; normalize
                // defensively when filtering is active.
                parsed_diagnostics.info(
                    "Import PackageName equals ObjectName (filtered-save workaround); "
                    "PackageName normalized to None when filtering is active",
                    "import-table");
                if (filter_editor_only) {
                    entry.package_name = NameRef{};
                }
            }
        }
        parsed_entries.push_back(entry);
    }
    end_offset = static_cast<std::uint64_t>(offset) + table_reader.position();
    entries_ = std::move(parsed_entries);
    diagnostics.merge(parsed_diagnostics);
    return {};
}

Status ImportTable::write(BinaryWriter& writer, const PackageFileVersion& versions) const {
    for (const ImportEntry& entry : entries_) {
        writer.write_name_ref(entry.class_package);
        writer.write_name_ref(entry.class_name);
        writer.write_i32(entry.outer_index);
        writer.write_name_ref(entry.object_name);
        if (versions.ue4_at_least(ue4_version::kNonOuterPackageImport)) {
            writer.write_name_ref(entry.has_package_name ? entry.package_name : NameRef{});
        }
        if (versions.ue5_at_least(ue5_version::kOptionalResources)) {
            writer.write_bool32(entry.import_optional);
        }
    }
    return {};
}

Status ExportTable::read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                         const PackageFileVersion& versions, const NameTable& names,
                         std::uint64_t header_limit, const ParseLimits& limits,
                         Diagnostics& diagnostics, std::uint64_t& end_offset) {
    (void)diagnostics;
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ExportCount is negative", "export-table"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ExportCount exceeds configured limit", "export-table"));
    }
    if (count == 0) {
        entries_.clear();
        end_offset = static_cast<std::uint64_t>(offset);
        return {};
    }
    if (offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero ExportCount has zero/negative ExportOffset",
                                          "export-table"));
    }
    std::uint64_t min_entry_size =
        kInt32FieldSize + kInt32FieldSize + kInt32FieldSize + kNameRefFieldSize + kInt32FieldSize +
        (versions.ue4_at_least(ue4_version::k64BitExportMapSizes) ? kInt64FieldSize
                                                                  : kInt32FieldSize) +
        (versions.ue4_at_least(ue4_version::k64BitExportMapSizes) ? kInt64FieldSize
                                                                  : kInt32FieldSize) +
        kBool32FieldSize + kBool32FieldSize + kBool32FieldSize + kInt32FieldSize;
    if (versions.ue4_at_least(ue4_version::kTemplateIndex)) {
        min_entry_size += kInt32FieldSize;
    }
    if (versions.ue4_at_least(ue4_version::kLoadForEditorGame)) {
        min_entry_size += kBool32FieldSize;
    }
    if (versions.ue4_at_least(ue4_version::kCookedAssetsInEditor)) {
        min_entry_size += kBool32FieldSize;
    }
    if (versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
        min_entry_size += kPreloadDependenciesFieldSize;
    }
    if (versions.ue5_at_least(ue5_version::kOptionalResources)) {
        min_entry_size += kBool32FieldSize;
    }
    if (versions.ue5_at_least(ue5_version::kTrackObjectExportIsInherited)) {
        min_entry_size += kBool32FieldSize;
    }
    if (versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        min_entry_size += kScriptSerializationOffsetsFieldSize;
    }
    if (versions.ue5 < ue5_version::kRemoveObjectExportPackageGuid) {
        min_entry_size += kGuidFieldSize;
    }
    BinaryReader table_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(offset), header_limit, "export-table",
                           static_cast<std::uint64_t>(count) * min_entry_size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::vector<ExportEntry> parsed_entries;
    parsed_entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        ExportEntry entry;
        Status status = table_reader.read_i32(entry.class_index);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = table_reader.read_i32(entry.super_index);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (versions.ue4_at_least(ue4_version::kTemplateIndex)) {
            status = table_reader.read_i32(entry.template_index);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        status = table_reader.read_i32(entry.outer_index);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = table_reader.read_name_ref(entry.object_name);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = table_reader.read_u32(entry.object_flags);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (versions.ue4_at_least(ue4_version::k64BitExportMapSizes)) {
            status = table_reader.read_i64(entry.serial_size);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = table_reader.read_i64(entry.serial_offset);
            if (!status) {
                return std::unexpected(status.error());
            }
        } else {
            std::int32_t size32 = 0;
            std::int32_t offset32 = 0;
            status = table_reader.read_i32(size32);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = table_reader.read_i32(offset32);
            if (!status) {
                return std::unexpected(status.error());
            }
            entry.serial_size = size32;
            entry.serial_offset = offset32;
        }
        status = table_reader.read_bool32(entry.forced_export);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = table_reader.read_bool32(entry.not_for_client);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = table_reader.read_bool32(entry.not_for_server);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (versions.ue5 < ue5_version::kRemoveObjectExportPackageGuid) {
            entry.has_package_guid = true;
            status = table_reader.read_guid(entry.package_guid);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if (versions.ue5_at_least(ue5_version::kTrackObjectExportIsInherited)) {
            status = table_reader.read_bool32(entry.is_inherited_instance);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        status = table_reader.read_u32(entry.package_flags);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (versions.ue4_at_least(ue4_version::kLoadForEditorGame)) {
            status = table_reader.read_bool32(entry.not_always_loaded_for_editor_game);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if (versions.ue4_at_least(ue4_version::kCookedAssetsInEditor)) {
            status = table_reader.read_bool32(entry.is_asset);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if (versions.ue5_at_least(ue5_version::kOptionalResources)) {
            status = table_reader.read_bool32(entry.generate_public_hash);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if (versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
            status = table_reader.read_i32(entry.first_export_dependency);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = table_reader.read_i32(entry.serialization_before_serialization_dependencies);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = table_reader.read_i32(entry.create_before_serialization_dependencies);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = table_reader.read_i32(entry.serialization_before_create_dependencies);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = table_reader.read_i32(entry.create_before_create_dependencies);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        if (versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
            entry.has_script_offsets = true;
            status = table_reader.read_i64(entry.script_serialization_start_offset);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = table_reader.read_i64(entry.script_serialization_end_offset);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        status = names.validate_reference(entry.object_name, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        parsed_entries.push_back(entry);
    }
    end_offset = static_cast<std::uint64_t>(offset) + table_reader.position();
    entries_ = std::move(parsed_entries);
    return {};
}

Status ExportTable::write(BinaryWriter& writer, const PackageFileVersion& versions) const {
    for (const ExportEntry& entry : entries_) {
        writer.write_i32(entry.class_index);
        writer.write_i32(entry.super_index);
        if (versions.ue4_at_least(ue4_version::kTemplateIndex)) {
            writer.write_i32(entry.template_index);
        }
        writer.write_i32(entry.outer_index);
        writer.write_name_ref(entry.object_name);
        writer.write_u32(entry.object_flags);
        if (versions.ue4_at_least(ue4_version::k64BitExportMapSizes)) {
            writer.write_i64(entry.serial_size);
            writer.write_i64(entry.serial_offset);
        } else {
            if (entry.serial_size < std::numeric_limits<std::int32_t>::min() ||
                entry.serial_size > std::numeric_limits<std::int32_t>::max() ||
                entry.serial_offset < std::numeric_limits<std::int32_t>::min() ||
                entry.serial_offset > std::numeric_limits<std::int32_t>::max()) {
                return std::unexpected(make_error(
                    ErrorCategory::invalid_argument,
                    "Export serial size/offset does not fit legacy 32-bit fields", "export-table"));
            }
            writer.write_i32(static_cast<std::int32_t>(entry.serial_size));
            writer.write_i32(static_cast<std::int32_t>(entry.serial_offset));
        }
        writer.write_bool32(entry.forced_export);
        writer.write_bool32(entry.not_for_client);
        writer.write_bool32(entry.not_for_server);
        if (versions.ue5 < ue5_version::kRemoveObjectExportPackageGuid) {
            writer.write_guid(entry.has_package_guid ? entry.package_guid : Guid{});
        }
        if (versions.ue5_at_least(ue5_version::kTrackObjectExportIsInherited)) {
            writer.write_bool32(entry.is_inherited_instance);
        }
        writer.write_u32(entry.package_flags);
        if (versions.ue4_at_least(ue4_version::kLoadForEditorGame)) {
            writer.write_bool32(entry.not_always_loaded_for_editor_game);
        }
        if (versions.ue4_at_least(ue4_version::kCookedAssetsInEditor)) {
            writer.write_bool32(entry.is_asset);
        }
        if (versions.ue5_at_least(ue5_version::kOptionalResources)) {
            writer.write_bool32(entry.generate_public_hash);
        }
        if (versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
            writer.write_i32(entry.first_export_dependency);
            writer.write_i32(entry.serialization_before_serialization_dependencies);
            writer.write_i32(entry.create_before_serialization_dependencies);
            writer.write_i32(entry.serialization_before_create_dependencies);
            writer.write_i32(entry.create_before_create_dependencies);
        }
        if (versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
            writer.write_i64(entry.script_serialization_start_offset);
            writer.write_i64(entry.script_serialization_end_offset);
        }
    }
    return {};
}

PackageIndexClassification classify_package_index(std::int32_t raw_index, std::int32_t export_count,
                                                  std::int32_t import_count) noexcept {
    PackageIndexClassification result;
    result.raw = raw_index;
    if (raw_index == 0) {
        result.kind = PackageIndexKind::null_reference;
        result.valid = true;
        return result;
    }
    if (raw_index > 0) {
        const std::int64_t export_index = static_cast<std::int64_t>(raw_index) - kPackageIndexBias;
        if (export_index >= 0 && export_index < static_cast<std::int64_t>(export_count)) {
            result.kind = PackageIndexKind::local_export;
            result.resolved_index = static_cast<std::int32_t>(export_index);
            result.valid = true;
        } else {
            result.kind = PackageIndexKind::invalid;
            result.valid = false;
        }
        return result;
    }
    const std::int64_t import_index = -static_cast<std::int64_t>(raw_index) - kPackageIndexBias;
    if (import_index >= 0 && import_index < static_cast<std::int64_t>(import_count)) {
        result.kind = PackageIndexKind::imported_reference;
        result.resolved_index = static_cast<std::int32_t>(import_index);
        result.valid = true;
        result.unresolved_external = true;
    } else {
        result.kind = PackageIndexKind::invalid;
        result.valid = false;
    }
    return result;
}

Status validate_package_index(std::int32_t raw_index, std::int32_t export_count,
                              std::int32_t import_count, std::string_view field,
                              std::uint64_t offset) {
    const PackageIndexClassification result =
        classify_package_index(raw_index, export_count, import_count);
    if (!result.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string(field) + " package index " +
                                              std::to_string(raw_index) + " is out of range for " +
                                              std::to_string(export_count) + " exports and " +
                                              std::to_string(import_count) + " imports",
                                          std::string(field), offset));
    }
    return {};
}

} // namespace libuasset
