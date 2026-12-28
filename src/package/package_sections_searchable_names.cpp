// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <cstdint>
#include <limits>
#include <utility>

#include "format/section_parse_util.h"
#include "format/section_util.h"
#include "package/package_section_validation.h"

namespace libuasset {

namespace {

/** Serialized size of a 32-bit field. */
constexpr std::uint64_t GInt32Size = 4U;
/** Serialized size of a name reference (package index and name index). */
constexpr std::uint64_t GNameRefSize = 8U;
/** Minimum serialized size of one searchable-name map entry. */
constexpr std::uint64_t GSearchableNameEntryMinSize = 8U;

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
        section_offset, header_limit, "searchable-names", "SearchableNamesOffset");
    if (!offset_status) {
        return offset_status;
    }
    Status count_status =
        validate_nonnegative_section_count(export_count, "searchable-names", "ExportCount");
    if (!count_status) {
        return count_status;
    }
    count_status =
        validate_nonnegative_section_count(import_count, "searchable-names", "ImportCount");
    if (!count_status) {
        return count_status;
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(reader, section_offset, header_limit,
                                                    "searchable-names", GInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t map_count = 0;
    Status status =
        read_bounded_collection_count(section_reader, map_count, GSearchableNameEntryMinSize,
                                      limits.max_section_entries, "searchable-names");
    if (!status) {
        return status;
    }
    parsed.entries.reserve(static_cast<std::size_t>(map_count));
    for (std::int32_t index = 0; index < map_count; ++index) {
        SearchableNameEntry entry;
        status = section_reader.read_i32(entry.package_index);
        if (!status) {
            return status;
        }
        status =
            validate_package_index(entry.package_index, export_count, import_count,
                                   "searchable-names key", section_reader.position() - GInt32Size);
        if (!status) {
            return status;
        }
        std::int32_t name_count = 0;
        status = read_bounded_collection_count(section_reader, name_count, GNameRefSize,
                                               limits.max_section_entries, "searchable-names");
        if (!status) {
            return status;
        }
        entry.names.resize(static_cast<std::size_t>(name_count));
        for (NameRef& name : entry.names) {
            status = section_reader.read_name_ref(name);
            if (!status) {
                return status;
            }
            status = names.validate_reference(name, limits);
            if (!status) {
                return status;
            }
        }
        parsed.entries.push_back(std::move(entry));
    }
    parsed.end_offset = section_offset + section_reader.position();
    *this = std::move(parsed);
    return {};
}

Status SearchableNamesSection::write(BinaryWriter& writer) const {
    if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Searchable names map too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const SearchableNameEntry& entry : entries) {
        writer.write_i32(entry.package_index);
        if (entry.names.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Searchable name list too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.names.size()));
        for (const NameRef& name : entry.names) {
            writer.write_name_ref(name);
        }
    }
    return {};
}

} // namespace libuasset
