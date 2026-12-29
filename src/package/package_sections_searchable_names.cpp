// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

#include "format/section_util.h"
#include "format/serialization_archive.h"
#include "package/package_section_validation.h"
#include "package/package_sections_archive.h"

namespace libuasset {

namespace {

/** Minimum serialized size of one searchable-name map entry. */
constexpr std::uint64_t GSearchableNameEntryMinSize = 8U;
/** Diagnostic section name for searchable names. */
constexpr const char* GSearchableNamesSection = "searchable-names";

/**
 * Transfers one searchable-name entry through a shared load/save layout.
 *
 * On load the package index and name references are validated against the
 * export/import counts and name table; save writes the stored values without
 * package validation.
 *
 * @tparam Archive Shared archive type.
 * @tparam Entry Mutable or const SearchableNameEntry type.
 * @param archive Shared archive.
 * @param entry Entry to transfer.
 * @param export_count Export table count for index validation.
 * @param import_count Import table count for index validation.
 * @param names Name table used to validate name references on load.
 * @param limits Parsing limits.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_searchable_name_entry(Archive& archive, Entry& entry, std::int32_t export_count,
                                     std::int32_t import_count, const NameTable& names,
                                     const ParseLimits& limits)
    requires std::same_as<std::remove_cvref_t<Entry>, SearchableNameEntry>
{
    const Status index_status = archive.i32(entry.package_index);
    if (!index_status) {
        return index_status;
    }
    if constexpr (Archive::is_loading) {
        const Status validate_status = validate_package_index(
            entry.package_index, export_count, import_count, "searchable-names key",
            archive.position() - package_sections_archive::GInt32Size);
        if (!validate_status) {
            return validate_status;
        }
    }
    std::int32_t name_count = 0;
    const Status count_status = package_sections_archive::serialize_collection_count(
        archive, name_count, package_sections_archive::GNameRefSize, limits.max_section_entries,
        GSearchableNamesSection, entry.names.size(), "Searchable name list too large");
    if (!count_status) {
        return count_status;
    }
    if constexpr (Archive::is_loading) {
        entry.names.resize(static_cast<std::size_t>(name_count));
    }
    for (std::size_t name_index = 0; name_index < entry.names.size(); ++name_index) {
        const Status reference_status = package_sections_archive::archive_name_ref_validated(
            archive, entry.names[name_index], names, limits);
        if (!reference_status) {
            return reference_status;
        }
    }
    return {};
}

} // namespace

Status SearchableNamesSection::read(BinaryReader& reader, std::uint64_t section_offset,
                                    std::int32_t export_count, std::int32_t import_count,
                                    const NameTable& names, std::uint64_t header_limit,
                                    const ParseLimits& limits, Diagnostics& diagnostics) {
    SearchableNamesSection parsed;
    parsed.present = section_offset != 0;
    parsed.offset = section_offset;
    parsed.end_offset = section_offset;
    (void)diagnostics;
    if (!parsed.present) {
        *this = std::move(parsed);
        return {};
    }
    const Status offset_status = validate_section_unsigned_field_offset(
        section_offset, header_limit, GSearchableNamesSection, "SearchableNamesOffset");
    if (!offset_status) {
        return offset_status;
    }
    Status count_status =
        validate_nonnegative_section_count(export_count, GSearchableNamesSection, "ExportCount");
    if (!count_status) {
        return count_status;
    }
    count_status =
        validate_nonnegative_section_count(import_count, GSearchableNamesSection, "ImportCount");
    if (!count_status) {
        return count_status;
    }
    BinaryReader section_reader;
    const Status reader_status =
        make_header_reader(reader, section_offset, header_limit, GSearchableNamesSection,
                           package_sections_archive::GInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    LoadArchive archive(section_reader, package_sections_archive::make_limits_context(limits));
    std::int32_t map_count = 0;
    Status status = package_sections_archive::serialize_collection_count(
        archive, map_count, GSearchableNameEntryMinSize, limits.max_section_entries,
        GSearchableNamesSection, 0U, {});
    if (!status) {
        return status;
    }
    parsed.entries.reserve(static_cast<std::size_t>(map_count));
    for (std::int32_t index = 0; index < map_count; ++index) {
        SearchableNameEntry entry;
        status = archive_searchable_name_entry(archive, entry, export_count, import_count, names,
                                               limits);
        if (!status) {
            return status;
        }
        parsed.entries.push_back(std::move(entry));
    }
    parsed.end_offset = section_offset + archive.position();
    *this = std::move(parsed);
    return {};
}

Status SearchableNamesSection::write(BinaryWriter& writer) const {
    SaveArchive archive(writer, SerializationContext{});
    std::int32_t map_count = 0;
    Status status = package_sections_archive::serialize_collection_count(
        archive, map_count, 0U, 0U, GSearchableNamesSection, entries.size(),
        "Searchable names map too large");
    if (!status) {
        return status;
    }
    const NameTable unused_names;
    const ParseLimits write_limits;
    for (const SearchableNameEntry& entry : entries) {
        status = archive_searchable_name_entry(archive, entry, 0, 0, unused_names, write_limits);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace libuasset
