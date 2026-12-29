// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>

#include "format/section_util.h"
#include "format/serialization_archive.h"
#include "package/package_section_validation.h"
#include "package/package_sections_archive.h"

namespace libuasset {

namespace {

/** Serialized size of one type resource: four name references. */
constexpr std::uint64_t GTypeResourceSize = 32U;
/** Serialized size of one hierarchy entry header: package index and supertype count. */
constexpr std::uint64_t GHierarchyEntryHeaderSize = 2U * package_sections_archive::GInt32Size;
/** Diagnostic section name for import type hierarchies. */
constexpr const char* GImportTypeSection = "import-type-hierarchies";

/**
 * Transfers one type resource through a shared load/save layout.
 *
 * On load all four name references are read first and then validated in the
 * legacy order; save writes the stored references unchanged.
 *
 * @tparam Archive Shared archive type.
 * @tparam Resource Mutable or const TypeResource type.
 * @param archive Shared archive.
 * @param resource Resource to transfer.
 * @param names Name table used to validate references on load.
 * @param limits Parsing limits.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Resource>
Status archive_type_resource(Archive& archive, Resource& resource, const NameTable& names,
                             const ParseLimits& limits)
    requires std::same_as<std::remove_cvref_t<Resource>, TypeResource>
{
    Status status = archive.name_ref(resource.type_name);
    if (!status) {
        return status;
    }
    status = archive.name_ref(resource.package_name);
    if (!status) {
        return status;
    }
    status = archive.name_ref(resource.class_name);
    if (!status) {
        return status;
    }
    status = archive.name_ref(resource.class_package_name);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        status = names.validate_reference(resource.type_name, limits);
        if (!status) {
            return status;
        }
        status = names.validate_reference(resource.package_name, limits);
        if (!status) {
            return status;
        }
        status = names.validate_reference(resource.class_name, limits);
        if (!status) {
            return status;
        }
        status = names.validate_reference(resource.class_package_name, limits);
        if (!status) {
            return status;
        }
    }
    return {};
}

/**
 * Transfers one import type hierarchy entry through a shared load/save layout.
 *
 * @tparam Archive Shared archive type.
 * @tparam Entry Mutable or const ImportTypeHierarchyEntry type.
 * @param archive Shared archive.
 * @param entry Entry to transfer.
 * @param export_count Export table count for package index validation.
 * @param import_count Import table count for package index validation.
 * @param names Name table used to validate references on load.
 * @param limits Parsing limits.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_import_type_hierarchy_entry(Archive& archive, Entry& entry,
                                           std::int32_t export_count, std::int32_t import_count,
                                           const NameTable& names, const ParseLimits& limits)
    requires std::same_as<std::remove_cvref_t<Entry>, ImportTypeHierarchyEntry>
{
    const Status index_status = archive.i32(entry.package_index);
    if (!index_status) {
        return index_status;
    }
    if constexpr (Archive::is_loading) {
        const Status validate_status = validate_package_index(
            entry.package_index, export_count, import_count, GImportTypeSection,
            archive.position() - package_sections_archive::GInt32Size);
        if (!validate_status) {
            return validate_status;
        }
    }
    std::int32_t super_count = 0;
    const Status count_status = package_sections_archive::serialize_collection_count(
        archive, super_count, GTypeResourceSize, limits.max_section_entries, GImportTypeSection,
        entry.super_types.size(), "Import type supertype list too large");
    if (!count_status) {
        return count_status;
    }
    if constexpr (Archive::is_loading) {
        entry.super_types.resize(static_cast<std::size_t>(super_count));
    }
    for (std::size_t resource_index = 0; resource_index < entry.super_types.size();
         ++resource_index) {
        const Status resource_status =
            archive_type_resource(archive, entry.super_types[resource_index], names, limits);
        if (!resource_status) {
            return resource_status;
        }
    }
    return {};
}

} // namespace

Status ImportTypeHierarchySection::read(BinaryReader& reader, std::int32_t section_offset,
                                        std::int32_t expected_count, std::int32_t export_count,
                                        std::int32_t import_count, const NameTable& names,
                                        std::uint64_t header_limit, const ParseLimits& limits,
                                        Diagnostics& diagnostics) {
    Status count_status = validate_nonnegative_section_count(expected_count, GImportTypeSection,
                                                             "ImportTypeHierarchiesCount");
    if (!count_status) {
        return count_status;
    }
    count_status =
        validate_nonnegative_section_count(export_count, GImportTypeSection, "ExportCount");
    if (!count_status) {
        return count_status;
    }
    count_status =
        validate_nonnegative_section_count(import_count, GImportTypeSection, "ImportCount");
    if (!count_status) {
        return count_status;
    }
    ImportTypeHierarchySection parsed;
    parsed.present = section_offset != 0;
    parsed.offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    parsed.end_offset = parsed.offset;
    (void)diagnostics;
    if (!parsed.present) {
        if (expected_count != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Nonzero ImportTypeHierarchiesCount with zero offset",
                                              GImportTypeSection));
        }
        *this = std::move(parsed);
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ImportTypeHierarchiesOffset is negative",
                                          GImportTypeSection));
    }
    BinaryReader section_reader;
    const Status reader_status =
        make_header_reader(reader, parsed.offset, header_limit, GImportTypeSection,
                           package_sections_archive::GInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    LoadArchive archive(section_reader, package_sections_archive::make_limits_context(limits));
    std::int32_t entry_count = 0;
    Status status = package_sections_archive::serialize_collection_count(
        archive, entry_count, GHierarchyEntryHeaderSize, limits.max_section_entries,
        GImportTypeSection, 0U, {});
    if (!status) {
        return status;
    }
    if (entry_count != expected_count) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Import type hierarchy section entry count " + std::to_string(entry_count) +
                " does not match summary count " + std::to_string(expected_count),
            GImportTypeSection, archive.position() - package_sections_archive::GInt32Size));
    }
    parsed.entries.reserve(static_cast<std::size_t>(entry_count));
    for (std::int32_t index = 0; index < entry_count; ++index) {
        ImportTypeHierarchyEntry entry;
        status = archive_import_type_hierarchy_entry(archive, entry, export_count, import_count,
                                                     names, limits);
        if (!status) {
            return status;
        }
        parsed.entries.push_back(std::move(entry));
    }
    parsed.end_offset = parsed.offset + archive.position();
    *this = std::move(parsed);
    return {};
}

Status ImportTypeHierarchySection::write(BinaryWriter& writer) const {
    SaveArchive archive(writer, SerializationContext{});
    std::int32_t entry_count = 0;
    Status status = package_sections_archive::serialize_collection_count(
        archive, entry_count, 0U, 0U, GImportTypeSection, entries.size(),
        "Import type hierarchy section too large");
    if (!status) {
        return status;
    }
    const NameTable unused_names;
    const ParseLimits write_limits;
    for (const ImportTypeHierarchyEntry& entry : entries) {
        status =
            archive_import_type_hierarchy_entry(archive, entry, 0, 0, unused_names, write_limits);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace libuasset
