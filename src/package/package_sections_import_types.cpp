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
/** Serialized size of one type resource: four name references. */
constexpr std::uint64_t GTypeResourceSize = 32U;
/** Serialized size of one hierarchy entry header: package index and supertype count. */
constexpr std::uint64_t GHierarchyEntryHeaderSize = 2U * GInt32Size;

} // namespace

Status ImportTypeHierarchySection::read(BinaryReader& reader, std::int32_t section_offset,
                                        std::int32_t expected_count, std::int32_t export_count,
                                        std::int32_t import_count, const NameTable& names,
                                        std::uint64_t header_limit, const ParseLimits& limits,
                                        Diagnostics& diagnostics) {
    Status count_status = validate_nonnegative_section_count(
        expected_count, "import-type-hierarchies", "ImportTypeHierarchiesCount");
    if (!count_status) {
        return count_status;
    }
    count_status =
        validate_nonnegative_section_count(export_count, "import-type-hierarchies", "ExportCount");
    if (!count_status) {
        return count_status;
    }
    count_status =
        validate_nonnegative_section_count(import_count, "import-type-hierarchies", "ImportCount");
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
                                              "import-type-hierarchies"));
        }
        *this = std::move(parsed);
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ImportTypeHierarchiesOffset is negative",
                                          "import-type-hierarchies"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, parsed.offset, header_limit, "import-type-hierarchies", GInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t entry_count = 0;
    Status status =
        read_bounded_collection_count(section_reader, entry_count, GHierarchyEntryHeaderSize,
                                      limits.max_section_entries, "import-type-hierarchies");
    if (!status) {
        return status;
    }
    if (entry_count != expected_count) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Import type hierarchy section entry count " + std::to_string(entry_count) +
                           " does not match summary count " + std::to_string(expected_count),
                       "import-type-hierarchies", section_reader.position() - GInt32Size));
    }
    parsed.entries.reserve(static_cast<std::size_t>(entry_count));
    for (std::int32_t index = 0; index < entry_count; ++index) {
        ImportTypeHierarchyEntry entry;
        status = section_reader.read_i32(entry.package_index);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.package_index, export_count, import_count,
                                        "import-type-hierarchies",
                                        section_reader.position() - GInt32Size);
        if (!status) {
            return status;
        }
        std::int32_t super_count = 0;
        status =
            read_bounded_collection_count(section_reader, super_count, GTypeResourceSize,
                                          limits.max_section_entries, "import-type-hierarchies");
        if (!status) {
            return status;
        }
        entry.super_types.resize(static_cast<std::size_t>(super_count));
        for (TypeResource& resource : entry.super_types) {
            status = section_reader.read_name_ref(resource.type_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.package_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.class_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.class_package_name);
            if (!status) {
                return status;
            }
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
        parsed.entries.push_back(std::move(entry));
    }
    parsed.end_offset = parsed.offset + section_reader.position();
    *this = std::move(parsed);
    return {};
}

Status ImportTypeHierarchySection::write(BinaryWriter& writer) const {
    if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Import type hierarchy section too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const ImportTypeHierarchyEntry& entry : entries) {
        writer.write_i32(entry.package_index);
        if (entry.super_types.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Import type supertype list too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.super_types.size()));
        for (const TypeResource& resource : entry.super_types) {
            writer.write_name_ref(resource.type_name);
            writer.write_name_ref(resource.package_name);
            writer.write_name_ref(resource.class_name);
            writer.write_name_ref(resource.class_package_name);
        }
    }
    return {};
}

} // namespace libuasset
