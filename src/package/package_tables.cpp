// SPDX-License-Identifier: MPL-2.0

#include "package/package_tables.h"

#include "format/section_util.h"

#include <algorithm>
#include <limits>
#include <map>

#include "core/ascii_case.h"

namespace libuasset {

namespace {

/** Length of the literal None name. */
constexpr std::size_t GNoneStringLength = 4U;

/** Package index bias converting zero-based array indices to package indices. */
constexpr std::int64_t GPackageIndexBias = 1;

/** Legacy UTF-16 code unit that terminates decoded strings for compatibility. */
constexpr char16_t GLegacyUtf16Terminator = 0xFFFFU;

/** Largest code unit that decodes to one ASCII byte. */
constexpr char16_t GMaxAsciiUnit = 0x7FU;

/** Validates one table package-index field with object-graph style diagnostics. */
Status validate_table_index(std::int32_t raw_index, std::int32_t export_count,
                            std::int32_t import_count, std::string_view field, std::string path,
                            std::uint64_t offset) {
    const Status status =
        validate_package_index(raw_index, export_count, import_count, field, offset);
    if (!status) {
        Error error = status.error();
        error.path = std::move(path);
        error.limit =
            "exports=" + std::to_string(export_count) + "|imports=" + std::to_string(import_count);
        return std::unexpected(std::move(error));
    }
    return {};
}

/** Builds the duplicate-detection key for the package's name comparison rules. */
std::string name_duplicate_key(const std::string& text, bool case_preserving) {
    std::string key = text;
    if (!case_preserving) {
        ascii_lower_in_place(key);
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
            if (unit == GLegacyUtf16Terminator) {
                break;
            }
            if (unit > GMaxAsciiUnit || matched >= GNoneStringLength) {
                return false;
            }
            if (ascii_lower(static_cast<char>(unit)) != ascii_lower(kNone[matched])) {
                return false;
            }
            ++matched;
        }
        return matched == GNoneStringLength;
    }
    if (value.ansi.size() != GNoneStringLength) {
        return false;
    }
    for (std::size_t index = 0U; index < GNoneStringLength; ++index) {
        if (ascii_lower(value.ansi[index]) != ascii_lower(kNone[index])) {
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
    if (!is_valid_index(index)) {
        return nullptr;
    }
    return &entries_[static_cast<std::size_t>(index)];
}

bool NameTable::is_valid_index(std::int32_t index) const noexcept {
    return index >= 0 && static_cast<std::size_t>(index) < entries_.size();
}

Status NameTable::validate_reference(const NameRef& reference, const ParseLimits& limits) const {
    (void)limits;
    if (!is_valid_index(reference.index)) {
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
    const NameEntryLayout layout = NameEntryLayout::from(versions);
    BinaryReader table_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(name_offset), header_limit,
                           "name-table", NameEntryLayout::GNameFieldMinimumSize, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    if (static_cast<std::uint64_t>(name_count) >
        table_reader.remaining() / layout.minimum_entry_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Name table count exceeds remaining input", "name-table",
                                          table_reader.position()));
    }
    const bool case_preserving = versions.ue4_at_least(NameEntryLayout::GCasePreservingGate);
    std::vector<NameEntry> parsed_entries;
    parsed_entries.reserve(static_cast<std::size_t>(name_count));
    Diagnostics parsed_diagnostics;
    std::map<std::string, std::int32_t> seen_names;
    SerializationContext context(versions, limits, &parsed_diagnostics);
    LoadArchive archive(table_reader, context);
    for (std::int32_t index = 0; index < name_count; ++index) {
        NameEntry entry;
        const Status entry_status =
            archive_name_entry(archive, entry, layout, limits.max_name_characters);
        if (!entry_status) {
            return std::unexpected(entry_status.error());
        }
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
        parsed_entries.push_back(std::move(entry));
    }
    end_offset = static_cast<std::uint64_t>(name_offset) + archive.position();
    if (name_count > 0 && !is_none_string(parsed_entries[0].name)) {
        parsed_diagnostics.info("Name table entry 0 is not 'None' (allowed but unusual)",
                                "name-table");
    }
    entries_ = std::move(parsed_entries);
    diagnostics.merge(parsed_diagnostics);
    return {};
}

Status NameTable::write(BinaryWriter& writer, const PackageFileVersion& versions) const {
    const NameEntryLayout layout = NameEntryLayout::from(versions);
    const SerializationContext context(versions);
    SaveArchive archive(writer, context);
    for (const NameEntry& entry : entries_) {
        const Status name_status = archive_name_entry(archive, entry, layout);
        if (!name_status) {
            return name_status;
        }
    }
    return {};
}

Status ImportTable::read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                         const PackageFileVersion& versions, const NameTable& names,
                         std::uint64_t header_limit, const ParseLimits& limits,
                         Diagnostics& diagnostics, std::uint64_t& end_offset,
                         std::int32_t export_count, bool filter_editor_only) {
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
    const ImportEntryLayout layout = ImportEntryLayout::from(versions);
    BinaryReader table_reader;
    const Status reader_status = make_header_reader(
        reader, static_cast<std::uint64_t>(offset), header_limit, "import-table",
        static_cast<std::uint64_t>(count) * layout.minimum_entry_size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::vector<ImportEntry> parsed_entries;
    parsed_entries.reserve(static_cast<std::size_t>(count));
    Diagnostics parsed_diagnostics;
    SerializationContext context(versions, limits, &parsed_diagnostics);
    LoadArchive archive(table_reader, context);
    for (std::int32_t index = 0; index < count; ++index) {
        ImportEntry entry;
        const std::uint64_t entry_offset = static_cast<std::uint64_t>(offset) + archive.position();
        const Status entry_status = archive_import_entry(archive, entry, layout);
        if (!entry_status) {
            return std::unexpected(entry_status.error());
        }
        Status status = names.validate_reference(entry.class_package, limits);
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
        status =
            validate_table_index(entry.outer_index, export_count, count, "import OuterIndex",
                                 "import[" + std::to_string(index) + "].OuterIndex", entry_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        parsed_entries.push_back(entry);
    }
    end_offset = static_cast<std::uint64_t>(offset) + archive.position();
    entries_ = std::move(parsed_entries);
    diagnostics.merge(parsed_diagnostics);
    return {};
}

Status ImportTable::write(BinaryWriter& writer, const PackageFileVersion& versions) const {
    const ImportEntryLayout layout = ImportEntryLayout::from(versions);
    const SerializationContext context(versions);
    SaveArchive archive(writer, context);
    for (const ImportEntry& entry : entries_) {
        const Status name_status = archive_import_entry(archive, entry, layout);
        if (!name_status) {
            return name_status;
        }
    }
    return {};
}

Status ExportTable::read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                         const PackageFileVersion& versions, const NameTable& names,
                         std::uint64_t header_limit, const ParseLimits& limits,
                         Diagnostics& diagnostics, std::uint64_t& end_offset,
                         std::int32_t import_count) {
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
    const ExportEntryLayout layout = ExportEntryLayout::from(versions);
    BinaryReader table_reader;
    const Status reader_status = make_header_reader(
        reader, static_cast<std::uint64_t>(offset), header_limit, "export-table",
        static_cast<std::uint64_t>(count) * layout.minimum_entry_size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::vector<ExportEntry> parsed_entries;
    parsed_entries.reserve(static_cast<std::size_t>(count));
    SerializationContext context(versions, limits, &diagnostics);
    LoadArchive archive(table_reader, context);
    for (std::int32_t index = 0; index < count; ++index) {
        ExportEntry entry;
        const std::uint64_t entry_offset = static_cast<std::uint64_t>(offset) + archive.position();
        const Status entry_status = archive_export_entry(archive, entry, layout);
        if (!entry_status) {
            return std::unexpected(entry_status.error());
        }
        Status status = names.validate_reference(entry.object_name, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        const std::string prefix = "export[" + std::to_string(index) + "].";
        status = validate_table_index(entry.class_index, count, import_count, "export ClassIndex",
                                      prefix + "ClassIndex", entry_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = validate_table_index(entry.super_index, count, import_count, "export SuperIndex",
                                      prefix + "SuperIndex", entry_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        status =
            validate_table_index(entry.template_index, count, import_count, "export TemplateIndex",
                                 prefix + "TemplateIndex", entry_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = validate_table_index(entry.outer_index, count, import_count, "export OuterIndex",
                                      prefix + "OuterIndex", entry_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        parsed_entries.push_back(entry);
    }
    end_offset = static_cast<std::uint64_t>(offset) + archive.position();
    entries_ = std::move(parsed_entries);
    return {};
}

Status ExportTable::write(BinaryWriter& writer, const PackageFileVersion& versions) const {
    const ExportEntryLayout layout = ExportEntryLayout::from(versions);
    const SerializationContext context(versions);
    SaveArchive archive(writer, context);
    for (const ExportEntry& entry : entries_) {
        const Status entry_status = archive_export_entry(archive, entry, layout);
        if (!entry_status) {
            return entry_status;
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
        const std::int64_t export_index = static_cast<std::int64_t>(raw_index) - GPackageIndexBias;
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
    const std::int64_t import_index = -static_cast<std::int64_t>(raw_index) - GPackageIndexBias;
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
