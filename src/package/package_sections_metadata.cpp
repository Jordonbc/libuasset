// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <cstdint>
#include <limits>
#include <string>
#include <utility>

#include "format/section_parse_util.h"
#include "format/section_util.h"
#include "package/package_section_validation.h"

namespace libuasset {

namespace {

/** Serialized size of a 32-bit field. */
constexpr std::uint64_t GInt32Size = 4U;
/** Serialized size of the metadata section's two count fields. */
constexpr std::uint64_t GMetadataHeaderSize = 8U;
/** Minimum serialized size of one metadata object entry. */
constexpr std::uint64_t GMetadataObjectEntryMinSize = 8U;
/** Minimum serialized size of one metadata root entry. */
constexpr std::uint64_t GMetadataRootEntryMinSize = 12U;
/** Minimum serialized size of one metadata tag pair. */
constexpr std::uint64_t GMetadataTagMinSize = 12U;

} // namespace

Status MetadataSection::read(BinaryReader& reader, std::int32_t section_offset,
                             const VersionView& versions, const NameTable& names,
                             const SoftObjectPathTable& soft_paths, std::uint64_t header_limit,
                             const ParseLimits& limits, Diagnostics& diagnostics) {
    MetadataSection parsed;
    parsed.present = section_offset != 0;
    parsed.offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    parsed.end_offset = parsed.offset;
    if (!parsed.present) {
        *this = std::move(parsed);
        return {};
    }
    const Status offset_status = validate_section_field_offset(
        section_offset, header_limit, "package-metadata", "MetaDataOffset");
    if (!offset_status) {
        return offset_status;
    }
    BinaryReader section_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(section_offset), header_limit,
                           "package-metadata", GMetadataHeaderSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t object_count = 0;
    std::int32_t root_count = 0;
    Status status =
        read_bounded_collection_count(section_reader, object_count, GMetadataObjectEntryMinSize,
                                      limits.max_section_entries, "package-metadata");
    if (!status) {
        return status;
    }
    status = read_bounded_collection_count(section_reader, root_count, GMetadataRootEntryMinSize,
                                           limits.max_section_entries, "package-metadata");
    if (!status) {
        return status;
    }
    const bool indexed_soft_paths =
        versions.ue5_at_least(ue5_version::kAddSoftObjectPathList) && !soft_paths.entries.empty();
    parsed.object_entries.reserve(static_cast<std::size_t>(object_count));
    for (std::int32_t index = 0; index < object_count; ++index) {
        MetadataObjectEntry entry;
        if (indexed_soft_paths) {
            std::int32_t path_index = 0;
            status = section_reader.read_i32(path_index);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (path_index < 0 ||
                static_cast<std::size_t>(path_index) >= soft_paths.entries.size()) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Package metadata soft object path index " + std::to_string(path_index) +
                        " is outside the soft object path table of " +
                        std::to_string(soft_paths.entries.size()) + " entries",
                    "package-metadata",
                    static_cast<std::uint64_t>(section_offset) + section_reader.position() -
                        GInt32Size));
            }
            entry.soft_object_path_index = path_index;
            entry.object_path = soft_paths.entries[static_cast<std::size_t>(path_index)];
        } else {
            ValueResult<SoftObjectPath> path =
                read_soft_object_path(section_reader, versions, names, limits, diagnostics);
            if (!path) {
                return std::unexpected(path.error());
            }
            entry.object_path = std::move(*path);
        }
        std::int32_t tag_count = 0;
        status = read_bounded_collection_count(section_reader, tag_count, GMetadataTagMinSize,
                                               limits.max_section_entries, "package-metadata");
        if (!status) {
            return status;
        }
        entry.tags.reserve(static_cast<std::size_t>(tag_count));
        for (std::int32_t tag_index = 0; tag_index < tag_count; ++tag_index) {
            MetadataTag tag;
            status = section_reader.read_name_ref(tag.key);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.key, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
            ValueResult<FString> value = section_reader.read_fstring(limits);
            if (!value) {
                return std::unexpected(value.error());
            }
            tag.value = std::move(*value);
            entry.tags.push_back(std::move(tag));
        }
        parsed.object_entries.push_back(std::move(entry));
    }
    parsed.root_entries.reserve(static_cast<std::size_t>(root_count));
    for (std::int32_t index = 0; index < root_count; ++index) {
        MetadataRootEntry entry;
        status = section_reader.read_name_ref(entry.key);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = names.validate_reference(entry.key, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<FString> value = section_reader.read_fstring(limits);
        if (!value) {
            return std::unexpected(value.error());
        }
        entry.value = std::move(*value);
        parsed.root_entries.push_back(std::move(entry));
    }
    parsed.end_offset = static_cast<std::uint64_t>(section_offset) + section_reader.position();
    *this = std::move(parsed);
    return {};
}

Status MetadataSection::write(BinaryWriter& writer, const VersionView& versions,
                              const SoftObjectPathTable& soft_paths) const {
    if (object_entries.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        root_entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Package metadata section too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(object_entries.size()));
    writer.write_i32(static_cast<std::int32_t>(root_entries.size()));
    const bool indexed_soft_paths =
        versions.ue5_at_least(ue5_version::kAddSoftObjectPathList) && !soft_paths.entries.empty();
    for (const MetadataObjectEntry& entry : object_entries) {
        if (indexed_soft_paths) {
            std::int32_t path_index = entry.soft_object_path_index;
            if (path_index < 0 ||
                static_cast<std::size_t>(path_index) >= soft_paths.entries.size() ||
                !(soft_paths.entries[static_cast<std::size_t>(path_index)] == entry.object_path)) {
                path_index = -1;
                for (std::size_t candidate = 0U; candidate < soft_paths.entries.size();
                     ++candidate) {
                    if (soft_paths.entries[candidate] == entry.object_path) {
                        path_index = static_cast<std::int32_t>(candidate);
                        break;
                    }
                }
            }
            if (path_index < 0) {
                return std::unexpected(make_error(
                    ErrorCategory::preservation,
                    "Package metadata object path is not present in the soft object path table",
                    "package-metadata"));
            }
            writer.write_i32(path_index);
        } else {
            const Status status = write_soft_object_path(writer, entry.object_path, versions);
            if (!status) {
                return status;
            }
        }
        if (entry.tags.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Metadata tag map too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.tags.size()));
        for (const MetadataTag& tag : entry.tags) {
            writer.write_name_ref(tag.key);
            const Status tag_status = writer.write_fstring(tag.value);
            if (!tag_status) {
                return tag_status;
            }
        }
    }
    for (const MetadataRootEntry& entry : root_entries) {
        writer.write_name_ref(entry.key);
        const Status status = writer.write_fstring(entry.value);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace libuasset
