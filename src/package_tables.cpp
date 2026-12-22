#include "package_tables.h"

#include <algorithm>
#include <cctype>
#include <limits>

namespace libuasset {

namespace {

Status read_header_limited_reader(BinaryReader& source, std::uint64_t offset,
                                  std::uint64_t header_limit, std::string_view section,
                                  std::uint64_t minimum_size, BinaryReader& out) {
    if (offset >= source.size() || offset >= header_limit) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(section) + " offset " + std::to_string(offset) +
                " is outside the header",
            std::string(section), offset));
    }
    if (minimum_size > header_limit - offset) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(section) + " minimum size exceeds remaining header",
            std::string(section), offset));
    }
    ValueResult<BinaryReader> reader = source.reader_at(offset, header_limit - offset);
    if (!reader) {
        return std::unexpected(reader.error());
    }
    out = *reader;
    return {};
}

bool is_none_string(const FString& value) {
    std::string text = value.to_utf8();
    if (text.size() != 4) {
        return false;
    }
    static constexpr char kNone[] = "None";
    for (std::size_t index = 0; index < 4; ++index) {
        const unsigned char left = static_cast<unsigned char>(text[index]);
        const unsigned char right = static_cast<unsigned char>(kNone[index]);
        if (std::tolower(left) != std::tolower(right)) {
            return false;
        }
    }
    return true;
}

} // namespace

const NameEntry* NameTable::get(std::int32_t index) const noexcept {
    if (index < 0 || static_cast<std::size_t>(index) >= entries_.size()) {
        return nullptr;
    }
    return &entries_[static_cast<std::size_t>(index)];
}

Status NameTable::validate_reference(const NameRef& reference, const ParseLimits& limits) const {
    (void)limits;
    if (reference.index < 0 || static_cast<std::size_t>(reference.index) >= entries_.size()) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "FName index " + std::to_string(reference.index) + " is outside name table of " +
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
            "FName index " + std::to_string(reference.index) + " is out of range",
            "name-table"));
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
    entries_.clear();
    if (name_count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "NameCount is negative", "name-table"));
    }
    if (static_cast<std::uint64_t>(name_count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "NameCount exceeds configured limit", "name-table"));
    }
    if (name_count == 0) {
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
        read_header_limited_reader(reader, static_cast<std::uint64_t>(name_offset), header_limit,
                                   "name-table", 4, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    const bool has_hashes = versions.ue4_at_least(ue4_version::kNameHashesSerialized);
    entries_.reserve(static_cast<std::size_t>(name_count));
    for (std::int32_t index = 0; index < name_count; ++index) {
        NameEntry entry;
        ValueResult<FString> name =
            table_reader.read_fstring(limits, limits.max_name_characters);
        if (!name) {
            return std::unexpected(name.error());
        }
        entry.name = std::move(*name);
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
        entries_.push_back(std::move(entry));
    }
    end_offset = static_cast<std::uint64_t>(name_offset) + table_reader.position();
    if (name_count > 0 && !is_none_string(entries_[0].name)) {
        diagnostics.info("Name table entry 0 is not 'None' (allowed but unusual)", "name-table");
    }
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
            const std::uint16_t non_case =
                entry.has_hashes ? entry.non_case_preserving_hash : 0U;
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
                         Diagnostics& diagnostics, std::uint64_t& end_offset) {
    entries_.clear();
    if (count < 0) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure, "ImportCount is negative", "import-table"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ImportCount exceeds configured limit", "import-table"));
    }
    if (count == 0) {
        end_offset = static_cast<std::uint64_t>(offset);
        return {};
    }
    if (offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero ImportCount has zero/negative ImportOffset",
                                          "import-table"));
    }
    std::uint64_t min_entry_size = 8 + 8 + 4 + 8;
    if (versions.ue4_at_least(ue4_version::kNonOuterPackageImport)) {
        min_entry_size += 8;
    }
    if (versions.ue5_at_least(ue5_version::kOptionalResources)) {
        min_entry_size += 4;
    }
    BinaryReader table_reader;
    const Status reader_status = read_header_limited_reader(
        reader, static_cast<std::uint64_t>(offset), header_limit, "import-table",
        static_cast<std::uint64_t>(count) * min_entry_size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    entries_.reserve(static_cast<std::size_t>(count));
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
            if (names.is_none(entry.package_name) && names.is_none(entry.object_name) &&
                entry.package_name == entry.object_name) {
                diagnostics.info("Import package name equals object name (filtered-save workaround)",
                                 "import-table");
            }
        }
        entries_.push_back(entry);
    }
    end_offset = static_cast<std::uint64_t>(offset) + table_reader.position();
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
    entries_.clear();
    if (count < 0) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure, "ExportCount is negative", "export-table"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ExportCount exceeds configured limit", "export-table"));
    }
    if (count == 0) {
        end_offset = static_cast<std::uint64_t>(offset);
        return {};
    }
    if (offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero ExportCount has zero/negative ExportOffset",
                                          "export-table"));
    }
    std::uint64_t min_entry_size = 4 + 4 + 4 + 8 + 4 + 8 + 8 + 4 + 4 + 4;
    if (versions.ue4_at_least(ue4_version::kTemplateIndex)) {
        min_entry_size += 4;
    }
    if (versions.ue4_at_least(ue4_version::kLoadForEditorGame)) {
        min_entry_size += 4;
    }
    if (versions.ue4_at_least(ue4_version::kCookedAssetsInEditor)) {
        min_entry_size += 4;
    }
    if (versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
        min_entry_size += 20;
    }
    if (versions.ue5_at_least(ue5_version::kOptionalResources)) {
        min_entry_size += 4;
    }
    if (versions.ue5_at_least(ue5_version::kTrackObjectExportIsInherited)) {
        min_entry_size += 4;
    }
    if (versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        min_entry_size += 16;
    }
    if (versions.ue5 < ue5_version::kRemoveObjectExportPackageGuid) {
        min_entry_size += 16;
    }
    BinaryReader table_reader;
    const Status reader_status = read_header_limited_reader(
        reader, static_cast<std::uint64_t>(offset), header_limit, "export-table",
        static_cast<std::uint64_t>(count) * min_entry_size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    entries_.reserve(static_cast<std::size_t>(count));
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
        entries_.push_back(entry);
    }
    end_offset = static_cast<std::uint64_t>(offset) + table_reader.position();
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
                    "Export serial size/offset does not fit legacy 32-bit fields",
                    "export-table"));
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

PackageIndexClassification classify_package_index(std::int32_t raw_index,
                                                  std::int32_t export_count,
                                                  std::int32_t import_count) noexcept {
    PackageIndexClassification result;
    result.raw = raw_index;
    if (raw_index == 0) {
        result.kind = PackageIndexKind::null_reference;
        result.valid = true;
        return result;
    }
    if (raw_index > 0) {
        const std::int64_t export_index = static_cast<std::int64_t>(raw_index) - 1;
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
    const std::int64_t import_index = -static_cast<std::int64_t>(raw_index) - 1;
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
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(field) + " package index " + std::to_string(raw_index) +
                " is out of range for " + std::to_string(export_count) + " exports and " +
                std::to_string(import_count) + " imports",
            std::string(field), offset));
    }
    return {};
}

Status DependsMap::read(BinaryReader& reader, std::int32_t export_count, std::int32_t offset,
                        std::int32_t import_count, std::uint64_t header_limit,
                        const ParseLimits& limits, Diagnostics& diagnostics,
                        std::uint64_t& end_offset) {
    export_dependencies.clear();
    present = offset != 0;
    if (!present) {
        end_offset = 0;
        return {};
    }
    if (export_count == 0) {
        end_offset = static_cast<std::uint64_t>(offset);
        return {};
    }
    if (offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "DependsOffset is negative", "depends-map"));
    }
    BinaryReader table_reader;
    const Status reader_status = read_header_limited_reader(
        reader, static_cast<std::uint64_t>(offset), header_limit, "depends-map", 4,
        table_reader);
    if (!reader_status) {
        return reader_status;
    }
    export_dependencies.resize(static_cast<std::size_t>(export_count));
    for (std::int32_t export_index = 0; export_index < export_count; ++export_index) {
        std::int32_t count = 0;
        Status status = table_reader.read_i32(count);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (count < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Dependency array count is negative", "depends-map",
                                              table_reader.position() - 4));
        }
        if (static_cast<std::uint64_t>(count) > limits.max_container_elements ||
            static_cast<std::uint64_t>(count) > table_reader.remaining() / 4U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Dependency array exceeds remaining input",
                                              "depends-map", table_reader.position() - 4));
        }
        std::vector<std::int32_t>& dependencies =
            export_dependencies[static_cast<std::size_t>(export_index)];
        dependencies.resize(static_cast<std::size_t>(count));
        for (std::int32_t& dependency : dependencies) {
            status = table_reader.read_i32(dependency);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = validate_package_index(dependency, export_count, import_count,
                                            "depends-map entry", table_reader.position() - 4);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (dependency == 0) {
                diagnostics.warning(ErrorCategory::none,
                                    "DependsMap contains a null package index", "depends-map",
                                    true, table_reader.position() - 4);
            }
        }
    }
    end_offset = static_cast<std::uint64_t>(offset) + table_reader.position();
    return {};
}

Status DependsMap::write(BinaryWriter& writer) const {
    for (const std::vector<std::int32_t>& dependencies : export_dependencies) {
        if (dependencies.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Dependency array too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(dependencies.size()));
        for (std::int32_t dependency : dependencies) {
            writer.write_i32(dependency);
        }
    }
    return {};
}

ValueResult<SoftObjectPath> read_soft_object_path(BinaryReader& reader, const VersionView& versions,
                                                  const NameTable& names,
                                                  const ParseLimits& limits,
                                                  Diagnostics& diagnostics) {
    SoftObjectPath path;
    if (versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames)) {
        if (!versions.soft_object_path_utf8_subpaths()) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "Soft object path uses the FMB<192 compatibility subpath encoding, which is not "
                "fully specified (Specifications/08-Object-References.md section 6.2)",
                "soft-object-path", reader.position()));
        }
        path.variant = SoftObjectPath::Variant::modern_direct;
        Status status = reader.read_name_ref(path.package_name);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_name_ref(path.asset_name);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<FUtf8String> sub_path = reader.read_utf8_string(limits);
        if (!sub_path) {
            return std::unexpected(sub_path.error());
        }
        path.sub_path = std::move(*sub_path);
        status = names.validate_reference(path.package_name, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = names.validate_reference(path.asset_name, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        return path;
    }
    if (versions.ue4_at_least(ue4_version::kSoftObjectPath)) {
        path.variant = SoftObjectPath::Variant::legacy_fname_fstring;
        Status status = reader.read_name_ref(path.legacy_asset_path);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<FString> sub_path = reader.read_fstring(limits);
        if (!sub_path) {
            return std::unexpected(sub_path.error());
        }
        path.legacy_sub_path = std::move(*sub_path);
        status = names.validate_reference(path.legacy_asset_path, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        // Preserve stored subpath bytes exactly rather than applying the
        // historical trailing-NUL trimming workaround; preservation mode keeps
        // the original representation.
        diagnostics.info("Decoded legacy FName+FString soft object path", "soft-object-path");
        return path;
    }
    path.variant = SoftObjectPath::Variant::legacy_fstring_only;
    ValueResult<FString> full_path = reader.read_fstring(limits);
    if (!full_path) {
        return std::unexpected(full_path.error());
    }
    path.legacy_full_path = std::move(*full_path);
    diagnostics.info("Decoded legacy FString-only soft object path", "soft-object-path");
    return path;
}

Status write_soft_object_path(BinaryWriter& writer, const SoftObjectPath& path,
                              const VersionView& versions) {
    if (versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames)) {
        writer.write_name_ref(path.package_name);
        writer.write_name_ref(path.asset_name);
        return writer.write_utf8_string(path.sub_path);
    }
    if (versions.ue4_at_least(ue4_version::kSoftObjectPath)) {
        writer.write_name_ref(path.legacy_asset_path);
        return writer.write_fstring(path.legacy_sub_path);
    }
    return writer.write_fstring(path.legacy_full_path);
}

Status SoftObjectPathTable::read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                                 const VersionView& versions, const NameTable& names,
                                 std::uint64_t header_limit, const ParseLimits& limits,
                                 Diagnostics& diagnostics, std::uint64_t& end_offset) {
    entries.clear();
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SoftObjectPathsCount is negative",
                                          "soft-object-path-list"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SoftObjectPathsCount exceeds configured limit",
                                          "soft-object-path-list"));
    }
    if (count == 0) {
        end_offset = static_cast<std::uint64_t>(offset);
        return {};
    }
    if (offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero SoftObjectPathsCount has zero/negative offset",
                                          "soft-object-path-list"));
    }
    BinaryReader table_reader;
    const Status reader_status =
        read_header_limited_reader(reader, static_cast<std::uint64_t>(offset), header_limit,
                                   "soft-object-path-list", 4, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        ValueResult<SoftObjectPath> path =
            read_soft_object_path(table_reader, versions, names, limits, diagnostics);
        if (!path) {
            return std::unexpected(path.error());
        }
        entries.push_back(std::move(*path));
    }
    end_offset = static_cast<std::uint64_t>(offset) + table_reader.position();
    return {};
}

Status SoftObjectPathTable::write(BinaryWriter& writer, const VersionView& versions) const {
    for (const SoftObjectPath& path : entries) {
        const Status status = write_soft_object_path(writer, path, versions);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace libuasset
