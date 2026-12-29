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

/** Serialized size of the metadata section's two count fields. */
constexpr std::uint64_t GMetadataHeaderSize = 2U * package_sections_archive::GInt32Size;
/** Minimum serialized size of one metadata object entry. */
constexpr std::uint64_t GMetadataObjectEntryMinSize = 8U;
/** Minimum serialized size of one metadata root entry. */
constexpr std::uint64_t GMetadataRootEntryMinSize = 12U;
/** Minimum serialized size of one metadata tag pair. */
constexpr std::uint64_t GMetadataTagMinSize = 12U;
/** Diagnostic section name for package metadata. */
constexpr const char* GMetadataSection = "package-metadata";

/**
 * Transfers one metadata name/value pair through a shared layout.
 *
 * Used for metadata tags and root entries, which both serialize a NameRef key
 * followed by an FString value. On load the key is validated before the value
 * is read.
 *
 * @tparam Archive Shared archive type.
 * @tparam Entry Mutable or const metadata entry type.
 * @param archive Shared archive.
 * @param entry Entry to transfer.
 * @param names Name table used to validate the key on load.
 * @param limits Parsing limits.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_metadata_name_value(Archive& archive, Entry& entry, const NameTable& names,
                                   const ParseLimits& limits) {
    const Status key_status = archive.name_ref(entry.key);
    if (!key_status) {
        return key_status;
    }
    if constexpr (Archive::is_loading) {
        const Status validate_status = names.validate_reference(entry.key, limits);
        if (!validate_status) {
            return validate_status;
        }
    }
    return archive.fstring(entry.value);
}

/**
 * Transfers one metadata object entry through one ordered field layout.
 *
 * The soft-object-path field is indexed or inline per version and table
 * availability; the indexed path transfer is shared while save recomputes the
 * stored index and load resolves the stored index. Tag count and tag record
 * layout are shared.
 *
 * @tparam Archive Shared archive type.
 * @tparam Entry Mutable or const MetadataObjectEntry type.
 * @param archive Shared archive.
 * @param entry Entry to transfer.
 * @param versions Version view controlling indexed path encoding.
 * @param names Name table used for inline paths and key validation.
 * @param soft_paths Soft-object-path table for indexed paths.
 * @param limits Parsing limits.
 * @param section_offset Section start offset for load diagnostics.
 * @param section_reader Borrowed section reader for inline load paths.
 * @param section_writer Borrowed writer for inline save paths.
 * @param diagnostics Diagnostics sink for inline load paths.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_metadata_object_entry(Archive& archive, Entry& entry, const VersionView& versions,
                                     const NameTable& names, const SoftObjectPathTable& soft_paths,
                                     const ParseLimits& limits, std::uint64_t section_offset,
                                     BinaryReader* section_reader, BinaryWriter* section_writer,
                                     Diagnostics* diagnostics)
    requires std::same_as<std::remove_cvref_t<Entry>, MetadataObjectEntry>
{
    const bool indexed_soft_paths =
        versions.ue5_at_least(ue5_version::kAddSoftObjectPathList) && !soft_paths.entries.empty();
    if (indexed_soft_paths) {
        std::int32_t path_index = 0;
        if constexpr (Archive::is_loading) {
            path_index = 0;
        } else {
            path_index = entry.soft_object_path_index;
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
                    GMetadataSection));
            }
        }
        const Status index_status = archive.i32(path_index);
        if (!index_status) {
            return index_status;
        }
        if constexpr (Archive::is_loading) {
            if (path_index < 0 ||
                static_cast<std::size_t>(path_index) >= soft_paths.entries.size()) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Package metadata soft object path index " + std::to_string(path_index) +
                        " is outside the soft object path table of " +
                        std::to_string(soft_paths.entries.size()) + " entries",
                    GMetadataSection,
                    section_offset + archive.position() - package_sections_archive::GInt32Size));
            }
            entry.soft_object_path_index = path_index;
            entry.object_path = soft_paths.entries[static_cast<std::size_t>(path_index)];
        }
    } else {
        if constexpr (Archive::is_loading) {
            ValueResult<SoftObjectPath> path =
                read_soft_object_path(*section_reader, versions, names, limits, *diagnostics);
            if (!path) {
                return std::unexpected(path.error());
            }
            entry.object_path = std::move(*path);
        } else {
            const Status path_status =
                write_soft_object_path(*section_writer, entry.object_path, versions);
            if (!path_status) {
                return path_status;
            }
        }
    }
    std::int32_t tag_count = 0;
    const Status count_status = package_sections_archive::serialize_collection_count(
        archive, tag_count, GMetadataTagMinSize, limits.max_section_entries, GMetadataSection,
        entry.tags.size(), "Metadata tag map too large");
    if (!count_status) {
        return count_status;
    }
    if constexpr (Archive::is_loading) {
        entry.tags.resize(static_cast<std::size_t>(tag_count));
    }
    for (std::size_t tag_index = 0; tag_index < entry.tags.size(); ++tag_index) {
        const Status tag_status =
            archive_metadata_name_value(archive, entry.tags[tag_index], names, limits);
        if (!tag_status) {
            return tag_status;
        }
    }
    return {};
}

/**
 * Transfers the metadata section body through one ordered field layout.
 *
 * @tparam Archive Shared archive type.
 * @tparam Section Mutable or const MetadataSection type.
 * @param archive Shared archive.
 * @param section Metadata section body to transfer.
 * @param versions Version view controlling indexed path encoding.
 * @param names Name table used to validate references on load.
 * @param soft_paths Soft-object-path table for indexed paths.
 * @param limits Parsing limits.
 * @param section_offset Section start offset for load diagnostics.
 * @param section_reader Borrowed section reader for inline load paths.
 * @param section_writer Borrowed writer for inline save paths.
 * @param diagnostics Diagnostics sink for inline load paths.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Section>
Status archive_metadata_section(Archive& archive, Section& section, const VersionView& versions,
                                const NameTable& names, const SoftObjectPathTable& soft_paths,
                                const ParseLimits& limits, std::uint64_t section_offset,
                                BinaryReader* section_reader, BinaryWriter* section_writer,
                                Diagnostics* diagnostics)
    requires std::same_as<std::remove_cvref_t<Section>, MetadataSection>
{
    std::int32_t object_count = 0;
    std::int32_t root_count = 0;
    if constexpr (Archive::is_loading) {
        Status status = archive.bounded_count(object_count, GMetadataObjectEntryMinSize,
                                              limits.max_section_entries, GMetadataSection);
        if (!status) {
            return status;
        }
        status = archive.bounded_count(root_count, GMetadataRootEntryMinSize,
                                       limits.max_section_entries, GMetadataSection);
        if (!status) {
            return status;
        }
        section.object_entries.resize(static_cast<std::size_t>(object_count));
    } else {
        if (section.object_entries.size() >
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
            section.root_entries.size() >
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Package metadata section too large"));
        }
        object_count = static_cast<std::int32_t>(section.object_entries.size());
        root_count = static_cast<std::int32_t>(section.root_entries.size());
        Status status = archive.i32(object_count);
        if (!status) {
            return status;
        }
        status = archive.i32(root_count);
        if (!status) {
            return status;
        }
    }
    for (std::size_t object_index = 0; object_index < section.object_entries.size();
         ++object_index) {
        const Status object_status = archive_metadata_object_entry(
            archive, section.object_entries[object_index], versions, names, soft_paths, limits,
            section_offset, section_reader, section_writer, diagnostics);
        if (!object_status) {
            return object_status;
        }
    }
    if constexpr (Archive::is_loading) {
        section.root_entries.resize(static_cast<std::size_t>(root_count));
    }
    for (std::size_t root_index = 0; root_index < section.root_entries.size(); ++root_index) {
        const Status root_status =
            archive_metadata_name_value(archive, section.root_entries[root_index], names, limits);
        if (!root_status) {
            return root_status;
        }
    }
    return {};
}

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
    const Status offset_status = validate_section_field_offset(section_offset, header_limit,
                                                               GMetadataSection, "MetaDataOffset");
    if (!offset_status) {
        return offset_status;
    }
    BinaryReader section_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(section_offset), header_limit,
                           GMetadataSection, GMetadataHeaderSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    LoadArchive archive(section_reader, SerializationContext(versions, limits, &diagnostics));
    const Status status =
        archive_metadata_section(archive, parsed, versions, names, soft_paths, limits,
                                 section_offset, &section_reader, nullptr, &diagnostics);
    if (!status) {
        return status;
    }
    parsed.end_offset = static_cast<std::uint64_t>(section_offset) + archive.position();
    *this = std::move(parsed);
    return {};
}

Status MetadataSection::write(BinaryWriter& writer, const VersionView& versions,
                              const SoftObjectPathTable& soft_paths) const {
    SaveArchive archive(writer, SerializationContext(versions));
    const NameTable unused_names;
    const ParseLimits write_limits;
    const Status status =
        archive_metadata_section(archive, *this, versions, unused_names, soft_paths, write_limits,
                                 0U, nullptr, &writer, nullptr);
    if (!status) {
        return status;
    }
    return {};
}

} // namespace libuasset
