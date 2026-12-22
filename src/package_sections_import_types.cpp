#include "package_sections.h"

#include <cstdint>
#include <limits>
#include <utility>

#include "section_parse_util.h"
#include "section_util.h"

namespace libuasset {

namespace {

/** Serialized size of a 32-bit field. */
constexpr std::uint64_t kInt32Size = 4U;
/** Serialized size of one type resource: four name references. */
constexpr std::uint64_t kTypeResourceSize = 32U;

} // namespace

Status ImportTypeHierarchySection::read(BinaryReader& reader, std::int32_t section_offset,
                                        std::int32_t expected_count, std::int32_t export_count,
                                        std::int32_t import_count, const NameTable& names,
                                        std::uint64_t header_limit, const ParseLimits& limits,
                                        Diagnostics& diagnostics) {
    entries.clear();
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (!present) {
        if (expected_count != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Nonzero ImportTypeHierarchiesCount with zero offset",
                                              "import-type-hierarchies"));
        }
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ImportTypeHierarchiesOffset is negative",
                                          "import-type-hierarchies"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "import-type-hierarchies", kInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t entry_count = 0;
    Status status =
        read_limited_count(section_reader, entry_count, "import-type-hierarchies", limits);
    if (!status) {
        return status;
    }
    if (entry_count != expected_count) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Import type hierarchy section entry count " + std::to_string(entry_count) +
                           " does not match summary count " + std::to_string(expected_count),
                       "import-type-hierarchies", section_reader.position() - kInt32Size));
    }
    entries.reserve(static_cast<std::size_t>(entry_count));
    for (std::int32_t index = 0; index < entry_count; ++index) {
        ImportTypeHierarchyEntry entry;
        status = section_reader.read_i32(entry.package_index);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.package_index, export_count, import_count,
                                        "import-type-hierarchies",
                                        section_reader.position() - kInt32Size);
        if (!status) {
            return status;
        }
        std::int32_t super_count = 0;
        status = read_limited_count(section_reader, super_count, "import-type-hierarchies", limits);
        if (!status) {
            return status;
        }
        if (static_cast<std::uint64_t>(super_count) >
            section_reader.remaining() / kTypeResourceSize) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import type supertype list exceeds remaining input",
                                              "import-type-hierarchies",
                                              section_reader.position()));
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
        entries.push_back(std::move(entry));
    }
    end_offset = offset + section_reader.position();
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
