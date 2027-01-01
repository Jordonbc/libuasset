// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "format/section_parse_util.h"
#include "format/section_util.h"
#include "format/serialization_archive.h"
#include "package/package.h"
#include "package/package_script_span.h"
#include "package/package_section_validation.h"
#include "package/package_sections_archive.h"
#include "package/package_validation.h"
#include "package/package_writer.h"

namespace libuasset {

namespace {

/** Uncooked packages have neither a summary preload list nor per-export preload blocks. */
constexpr std::int32_t GNoPreloadDependency = -1;

/** Fixed header size of a thumbnail payload: width, height and data size. */
constexpr std::uint64_t GThumbnailPayloadHeaderSize = 12U;
/** Minimum serialized size of one thumbnail table entry: two FStrings and a file offset. */
constexpr std::uint64_t GMinimumThumbnailEntrySize = 12U;
/** Bit index shift used to address a 32-bit word. */
constexpr unsigned GBitWordShift = 5U;
/** Bit index mask selecting the bit within a 32-bit word. */
constexpr unsigned GBitWordMask = 31U;
/** Sentinel for an absent registry dependency record offset. */
constexpr std::int64_t GAbsentDependencyOffset = -1;

/**
 * Transfers one thumbnail table entry through a shared field layout.
 *
 * On load the two FStrings and stored file offset are read; on save the same
 * strings are written followed by the computed absolute payload offset.
 *
 * @tparam Archive Shared archive type.
 * @tparam Entry Mutable or const thumbnail table entry type.
 * @param archive Shared archive.
 * @param entry Entry to transfer.
 * @param save_absolute_offset Computed payload offset on save.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_thumbnail_table_entry(Archive& archive, Entry& entry,
                                     std::uint64_t save_absolute_offset)
    requires std::same_as<std::remove_cvref_t<Entry>, ThumbnailTableEntry>
{
    Status status = archive.fstring(entry.object_class_name);
    if (!status) {
        return status;
    }
    status = archive.fstring(entry.object_path_without_package_name);
    if (!status) {
        return status;
    }
    std::int32_t offset = 0;
    if constexpr (Archive::is_loading) {
        offset = 0;
    } else {
        if (save_absolute_offset >
            static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Thumbnail payload offset exceeds int32",
                                              "thumbnails"));
        }
        offset = static_cast<std::int32_t>(save_absolute_offset);
    }
    status = archive.i32(offset);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        entry.original_file_offset = offset;
    }
    return {};
}

/**
 * Transfers one encoded thumbnail payload through a shared field layout.
 *
 * The width, signed-height JPEG convention, data size and encoded bytes use
 * one field order. Load validates dimensions and data bounds; save encodes the
 * JPEG sign and rejects oversized image data.
 *
 * @tparam Archive Shared archive type.
 * @tparam Thumbnail Mutable or const thumbnail payload type.
 * @param archive Shared archive.
 * @param thumbnail Thumbnail payload to transfer.
 * @param load_file_offset Entry file offset used for load diagnostics.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Thumbnail>
Status archive_thumbnail_payload(Archive& archive, Thumbnail& thumbnail,
                                 std::int32_t load_file_offset)
    requires std::same_as<std::remove_cvref_t<Thumbnail>, ObjectThumbnail>
{
    std::int32_t width = 0;
    std::int32_t height = 0;
    if constexpr (Archive::is_loading) {
        width = 0;
        height = 0;
    } else {
        width = thumbnail.width;
        height = thumbnail.is_jpeg ? -thumbnail.height : thumbnail.height;
    }
    Status status = archive.i32(width);
    if (!status) {
        return status;
    }
    status = archive.i32(height);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        thumbnail.width = width;
        if (width < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Thumbnail width is negative", "thumbnail-payload",
                                              static_cast<std::uint64_t>(load_file_offset)));
        }
        if (height < 0) {
            thumbnail.is_jpeg = true;
            constexpr std::int32_t kHeightMin = std::numeric_limits<std::int32_t>::min();
            if (height == kHeightMin) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Thumbnail height overflow",
                                                  "thumbnail-payload"));
            }
            height = -height;
        }
        thumbnail.height = height;
    }
    std::int32_t data_size = 0;
    if constexpr (Archive::is_loading) {
        data_size = 0;
    } else {
        if (thumbnail.compressed_data.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Thumbnail image data too large"));
        }
        data_size = static_cast<std::int32_t>(thumbnail.compressed_data.size());
    }
    status = archive.i32(data_size);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        if (data_size < 0 || static_cast<std::uint64_t>(data_size) > archive.remaining()) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure, "Thumbnail data size is invalid/truncated",
                "thumbnail-payload", archive.position() - package_sections_archive::GInt32Size));
        }
        thumbnail.compressed_data.resize(static_cast<std::size_t>(data_size));
        status = archive.reader().read_into(thumbnail.compressed_data);
        if (!status) {
            return status;
        }
    } else {
        status = archive.bytes(std::span<const std::uint8_t>(thumbnail.compressed_data.data(),
                                                             thumbnail.compressed_data.size()));
        if (!status) {
            return status;
        }
    }
    return {};
}

Status validate_writer_name_ref(const NameTable& names, const NameRef& reference,
                                const std::string& field) {
    const Status status = names.validate_reference(reference, ParseLimits{});
    if (!status) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          field + " references an out-of-range name index",
                                          "write-validation"));
    }
    return {};
}

Status validate_writer_soft_path(const NameTable& names, const SoftObjectPath& path,
                                 const VersionView& view) {
    if (view.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames)) {
        Status status =
            validate_writer_name_ref(names, path.package_name, "soft object path package name");
        if (!status) {
            return status;
        }
        return validate_writer_name_ref(names, path.asset_name, "soft object path asset name");
    }
    if (view.ue4_at_least(ue4_version::kSoftObjectPath)) {
        return validate_writer_name_ref(names, path.legacy_asset_path,
                                        "soft object path asset path");
    }
    return {};
}

} // namespace

Status validate_programmatic_package(const Package& package) {
    Package mutable_package = package;
    Status status = validate_object_graph(mutable_package);
    if (!status) {
        return status;
    }
    // Validate the original inputs, not the summary normalized for output. On pre-507
    // versions these fields cannot be serialized; do not silently discard supplied data.
    if (package.summary.preload_dependency_count != GNoPreloadDependency ||
        !package.preload_dependencies.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "A new uncooked package requires PreloadDependencyCount = -1 and no preload entries; "
            "no output was produced",
            "preload-dependencies"));
    }
    const std::uint64_t export_count_u64 = package.exports.size();
    const std::uint64_t import_count_u64 = package.imports.size();
    if (export_count_u64 > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) ||
        import_count_u64 > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Import/export table exceeds int32 count range",
                                          "write-validation"));
    }
    const std::int32_t export_count = static_cast<std::int32_t>(export_count_u64);
    const std::int32_t import_count = static_cast<std::int32_t>(import_count_u64);
    const VersionView view(package.summary.versions, package.summary.custom_versions);
    const NameTable& names = package.names;

    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        const ExportEntry& entry = package.exports[index];
        if (entry.template_index != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export " + std::to_string(index) +
                                                  ": TemplateIndex must be 0 for a newly authored "
                                                  "uncooked export; no output was produced",
                                              "export-table"));
        }
        if (entry.first_export_dependency != GNoPreloadDependency ||
            entry.serialization_before_serialization_dependencies != 0 ||
            entry.create_before_serialization_dependencies != 0 ||
            entry.serialization_before_create_dependencies != 0 ||
            entry.create_before_create_dependencies != 0) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export " + std::to_string(index) +
                    " in a new uncooked package requires FirstExportDependency = -1 and all four "
                    "dependency counts = 0; no output was produced",
                "export-table"));
        }
        status = validate_writer_name_ref(names, entry.object_name, "export object name");
        if (!status) {
            return status;
        }
        const std::uint64_t payload_size =
            entry.serial_size < 0 ? 0U : static_cast<std::uint64_t>(entry.serial_size);
        if (const char* problem =
                export_script_span_error(view.ue5_at_least(ue5_version::kScriptSerializationOffset),
                                         entry.script_serialization_start_offset,
                                         entry.script_serialization_end_offset, payload_size)) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export " + std::to_string(index) + ": " + problem,
                                              "write-validation"));
        }
    }
    for (const ImportEntry& entry : package.imports) {
        status = validate_writer_name_ref(names, entry.class_package, "import class package");
        if (!status) {
            return status;
        }
        status = validate_writer_name_ref(names, entry.class_name, "import class name");
        if (!status) {
            return status;
        }
        status = validate_writer_name_ref(names, entry.object_name, "import object name");
        if (!status) {
            return status;
        }
        if (entry.has_package_name) {
            status = validate_writer_name_ref(names, entry.package_name, "import package name");
            if (!status) {
                return status;
            }
        }
    }
    for (const NameRef& reference : package.soft_package_references.references) {
        status = validate_writer_name_ref(names, reference, "soft package reference");
        if (!status) {
            return status;
        }
    }
    if (package.depends_map.present) {
        if (package.depends_map.export_dependencies.size() != package.exports.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "DependsMap entry count does not match ExportCount",
                                              "write-validation"));
        }
        for (const std::vector<std::int32_t>& dependencies :
             package.depends_map.export_dependencies) {
            for (std::int32_t dependency : dependencies) {
                if (dependency == 0) {
                    return std::unexpected(make_error(
                        ErrorCategory::malformed_structure,
                        "DependsMap entry is a null package index; no output was produced",
                        "depends-map"));
                }
                status = validate_package_index(dependency, export_count, import_count,
                                                "DependsMap entry", 0);
                if (!status) {
                    Error error = status.error();
                    error.section = "depends-map";
                    error.no_output = true;
                    return std::unexpected(std::move(error));
                }
            }
        }
    }
    for (const SoftObjectPath& path : package.soft_object_paths.entries) {
        status = validate_writer_soft_path(names, path, view);
        if (!status) {
            return status;
        }
    }
    for (const MetadataObjectEntry& entry : package.metadata.object_entries) {
        status = validate_writer_soft_path(names, entry.object_path, view);
        if (!status) {
            return status;
        }
        for (const MetadataTag& tag : entry.tags) {
            status = validate_writer_name_ref(names, tag.key, "metadata tag key");
            if (!status) {
                return status;
            }
        }
    }
    for (const MetadataRootEntry& entry : package.metadata.root_entries) {
        status = validate_writer_name_ref(names, entry.key, "metadata root key");
        if (!status) {
            return status;
        }
    }
    for (const SearchableNameEntry& entry : package.searchable_names.entries) {
        status = validate_package_index(entry.package_index, export_count, import_count,
                                        "searchable names package index", 0);
        if (!status) {
            return status;
        }
        for (const NameRef& reference : entry.names) {
            status = validate_writer_name_ref(names, reference, "searchable name");
            if (!status) {
                return status;
            }
        }
    }
    for (const ImportTypeHierarchyEntry& entry : package.import_type_hierarchies.entries) {
        status = validate_package_index(entry.package_index, export_count, import_count,
                                        "import type hierarchy package index", 0);
        if (!status) {
            return status;
        }
        for (const TypeResource& resource : entry.super_types) {
            status = validate_writer_name_ref(names, resource.type_name,
                                              "import type hierarchy type name");
            if (!status) {
                return status;
            }
            status = validate_writer_name_ref(names, resource.package_name,
                                              "import type hierarchy package name");
            if (!status) {
                return status;
            }
            status = validate_writer_name_ref(names, resource.class_name,
                                              "import type hierarchy class name");
            if (!status) {
                return status;
            }
            status = validate_writer_name_ref(names, resource.class_package_name,
                                              "import type hierarchy class package name");
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

Status ThumbnailSection::read(BinaryReader& reader, std::int32_t section_offset,
                              std::uint64_t header_limit, const ParseLimits& limits,
                              Diagnostics& diagnostics,
                              std::span<const std::uint64_t> section_starts,
                              std::uint64_t payload_lower_limit) {
    ThumbnailSection parsed;
    parsed.present = section_offset != 0;
    parsed.offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    parsed.end_offset = parsed.offset;
    (void)diagnostics;
    if (!parsed.present) {
        *this = std::move(parsed);
        return {};
    }
    const Status offset_status = validate_section_field_offset(
        section_offset, header_limit, "thumbnails", "ThumbnailTableOffset");
    if (!offset_status) {
        return offset_status;
    }
    if (payload_lower_limit != 0U && parsed.offset < payload_lower_limit) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Thumbnail table offset points inside the package summary", "thumbnails",
                       parsed.offset));
    }
    BinaryReader table_reader;
    const Status reader_status =
        make_header_reader(reader, parsed.offset, header_limit, "thumbnails",
                           package_sections_archive::GInt32Size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    LoadArchive table_archive(table_reader, package_sections_archive::make_limits_context(limits));
    std::int32_t count = 0;
    Status status = package_sections_archive::serialize_collection_count(
        table_archive, count, GMinimumThumbnailEntrySize, limits.max_section_entries, "thumbnails",
        0U, {});
    if (!status) {
        return status;
    }
    parsed.entries.reserve(static_cast<std::size_t>(count));
    std::vector<std::uint64_t> payload_starts;
    payload_starts.reserve(static_cast<std::size_t>(count));
    const std::uint64_t payload_lower = payload_lower_limit == 0U ? 1U : payload_lower_limit;
    for (std::int32_t index = 0; index < count; ++index) {
        ThumbnailTableEntry entry;
        status = archive_thumbnail_table_entry(table_archive, entry, 0U);
        if (!status) {
            return status;
        }
        if (entry.original_file_offset <= 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Thumbnail payload offset " +
                                                  std::to_string(entry.original_file_offset) +
                                                  " must be positive",
                                              "thumbnails", entry.original_file_offset));
        }
        const std::string payload_field = "Thumbnails[" + std::to_string(index) + "].FileOffset";
        const std::uint64_t payload_offset = static_cast<std::uint64_t>(entry.original_file_offset);
        const Status payload_offset_status =
            section_starts.empty()
                ? validate_section_range_bounds(payload_offset, 1U, header_limit, "thumbnails",
                                                payload_field)
                : validate_unsectioned_offset(payload_offset, payload_lower, header_limit,
                                              section_starts, "thumbnails");
        if (!payload_offset_status) {
            return payload_offset_status;
        }
        if (section_starts.empty() && payload_offset < payload_lower) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Thumbnail payload offset points inside the package summary",
                           "thumbnails", payload_offset));
        }
        const std::uint64_t section_limit =
            section_starts.empty()
                ? header_limit
                : section_upper_bound(payload_offset, header_limit, section_starts);
        if (!section_starts.empty()) {
            if (payload_offset >= parsed.offset) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Thumbnail payload offset is not before the thumbnail table",
                               "thumbnails", payload_offset));
            }
            if (section_limit > parsed.offset) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Thumbnail payload window crosses the thumbnail table", "thumbnails",
                               payload_offset));
            }
        }
        payload_starts.push_back(payload_offset);
        parsed.entries.push_back(std::move(entry));
    }
    parsed.end_offset = parsed.offset + table_archive.position();
    std::sort(payload_starts.begin(), payload_starts.end());
    for (std::size_t index = 0U; index < parsed.entries.size(); ++index) {
        ThumbnailTableEntry& entry = parsed.entries[index];
        const std::string payload_field = "Thumbnails[" + std::to_string(index) + "].FileOffset";
        const std::uint64_t payload_offset = static_cast<std::uint64_t>(entry.original_file_offset);
        std::uint64_t payload_limit =
            section_starts.empty()
                ? header_limit
                : section_upper_bound(payload_offset, header_limit, section_starts);
        const std::vector<std::uint64_t>::const_iterator next_payload =
            std::upper_bound(payload_starts.begin(), payload_starts.end(), payload_offset);
        if (next_payload != payload_starts.end() && *next_payload < payload_limit) {
            payload_limit = *next_payload;
        }
        const Status payload_span =
            validate_section_range_bounds(payload_offset, GThumbnailPayloadHeaderSize,
                                          payload_limit, "thumbnails", payload_field);
        if (!payload_span) {
            return payload_span;
        }
        BinaryReader payload_reader;
        const Status payload_status =
            make_header_reader(reader, payload_offset, payload_limit, "thumbnail-payload",
                               GThumbnailPayloadHeaderSize, payload_reader);
        if (!payload_status) {
            return payload_status;
        }
        LoadArchive payload_archive(payload_reader,
                                    package_sections_archive::make_limits_context(limits));
        status =
            archive_thumbnail_payload(payload_archive, entry.thumbnail, entry.original_file_offset);
        if (!status) {
            return status;
        }
        entry.original_payload_offset = payload_offset;
        entry.original_payload_size =
            GThumbnailPayloadHeaderSize +
            static_cast<std::uint64_t>(entry.thumbnail.compressed_data.size());
    }
    *this = std::move(parsed);
    return {};
}

std::uint64_t ThumbnailSection::serialized_size() const {
    BinaryWriter writer(false);
    const Status status = write(writer, 0);
    if (!status) {
        return 0;
    }
    return writer.size();
}

Status ThumbnailSection::write(BinaryWriter& writer, std::uint64_t section_file_offset) const {
    SaveArchive archive(writer, SerializationContext{});
    std::vector<std::uint64_t> relative_offsets;
    relative_offsets.reserve(entries.size());
    for (const ThumbnailTableEntry& entry : entries) {
        relative_offsets.push_back(writer.size());
        const Status payload_status = archive_thumbnail_payload(archive, entry.thumbnail, 0);
        if (!payload_status) {
            return payload_status;
        }
    }
    std::int32_t count = 0;
    Status status = package_sections_archive::serialize_collection_count(
        archive, count, 0U, 0U, "thumbnails", entries.size(), "Thumbnail table too large");
    if (!status) {
        return status;
    }
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const ThumbnailTableEntry& entry = entries[index];
        const std::uint64_t absolute_offset = section_file_offset + relative_offsets[index];
        status = archive_thumbnail_table_entry(archive, entry, absolute_offset);
        if (!status) {
            return status;
        }
    }
    return {};
}

bool BitArray::get(std::int32_t index) const noexcept {
    if (index < 0 || index >= num_bits) {
        return false;
    }
    const std::size_t word_index = static_cast<std::size_t>(index) >> GBitWordShift;
    if (word_index >= words.size()) {
        return false;
    }
    return (words[word_index] & (1U << (static_cast<unsigned>(index) & GBitWordMask))) != 0U;
}

Status AssetRegistrySection::write(BinaryWriter& writer, const PackageFileVersion& versions,
                                   std::uint64_t section_file_offset) const {
    BinaryWriter main_writer(writer.byte_swapped());
    if (has_dependency_offset_field) {
        main_writer.write_i64(dependency.present ? 0 : GAbsentDependencyOffset);
    }
    if (objects.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Asset registry object list too large"));
    }
    main_writer.write_i32(static_cast<std::int32_t>(objects.size()));
    for (const RegistryObjectEntry& entry : objects) {
        Status status = main_writer.write_fstring(entry.object_path);
        if (!status) {
            return status;
        }
        status = main_writer.write_fstring(entry.object_class_name);
        if (!status) {
            return status;
        }
        if (entry.tags.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Asset registry tag list too large"));
        }
        main_writer.write_i32(static_cast<std::int32_t>(entry.tags.size()));
        for (const RegistryTag& tag : entry.tags) {
            status = main_writer.write_fstring(tag.key);
            if (!status) {
                return status;
            }
            status = main_writer.write_fstring(tag.value);
            if (!status) {
                return status;
            }
        }
    }
    const std::uint64_t main_size = main_writer.size();
    if (has_dependency_offset_field && dependency.present) {
        const Status patch_status =
            main_writer.patch_i64(0, static_cast<std::int64_t>(section_file_offset + main_size));
        if (!patch_status) {
            return patch_status;
        }
    }
    writer.write_bytes(main_writer.view());
    if (!dependency.present) {
        return {};
    }
    Status status =
        write_bit_array(writer, dependency.import_used_in_game, "registry-import-used-in-game");
    if (!status) {
        return status;
    }
    status = write_bit_array(writer, dependency.soft_package_used_in_game,
                             "registry-soft-package-used-in-game");
    if (!status) {
        return status;
    }
    if (versions.ue5_at_least(ue5_version::kAssetRegistryPackageBuildDependencies)) {
        if (dependency.extra_package_dependencies.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Extra dependency list too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(dependency.extra_package_dependencies.size()));
        for (const ExtraPackageDependency& extra : dependency.extra_package_dependencies) {
            writer.write_name_ref(extra.name);
            writer.write_u32(extra.flags);
        }
    } else if (!dependency.extra_package_dependencies.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::preservation,
            "ExtraPackageDependencies present but package UE5 version predates gate 1013",
            "asset-registry-dependencies"));
    }
    return {};
}

} // namespace libuasset
