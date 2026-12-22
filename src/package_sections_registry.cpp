#include "package_sections.h"

#include <limits>
#include <string_view>
#include <utility>

#include "section_parse_util.h"
#include "section_util.h"

namespace libuasset {

namespace {

/** Minimum size of a section beginning with a single int32 count. */
constexpr std::uint64_t kSectionCountFieldSize = 4U;
/** Fixed header size of a thumbnail payload: width, height and data size. */
constexpr std::uint64_t kThumbnailPayloadHeaderSize = 12U;
/** Minimum size of a TBitArray header: bit count and word count. */
constexpr std::uint64_t kBitArrayHeaderSize = 8U;
/** Serialized size of one extra package dependency entry: name ref and flags. */
constexpr std::uint64_t kExtraDependencyEntrySize = 12U;
/** Bit index shift used to address a 32-bit word. */
constexpr unsigned kBitWordShift = 5U;
/** Bit index mask selecting the bit within a 32-bit word. */
constexpr unsigned kBitWordMask = 31U;

} // namespace

Status ThumbnailSection::read(BinaryReader& reader, std::int32_t section_offset,
                              std::uint64_t header_limit, const ParseLimits& limits,
                              Diagnostics& diagnostics) {
    entries.clear();
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (!present) {
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ThumbnailTableOffset is negative", "thumbnails"));
    }
    BinaryReader table_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "thumbnails", kSectionCountFieldSize, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t count = 0;
    Status status = read_limited_count(table_reader, count, "thumbnails", limits);
    if (!status) {
        return status;
    }
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        ThumbnailTableEntry entry;
        ValueResult<FString> class_name = table_reader.read_fstring(limits);
        if (!class_name) {
            return std::unexpected(class_name.error());
        }
        entry.object_class_name = std::move(*class_name);
        ValueResult<FString> object_path = table_reader.read_fstring(limits);
        if (!object_path) {
            return std::unexpected(object_path.error());
        }
        entry.object_path_without_package_name = std::move(*object_path);
        status = table_reader.read_i32(entry.original_file_offset);
        if (!status) {
            return status;
        }
        if (entry.original_file_offset <= 0 ||
            static_cast<std::uint64_t>(entry.original_file_offset) +
                    kThumbnailPayloadHeaderSize >
                header_limit) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Thumbnail payload offset " + std::to_string(entry.original_file_offset) +
                    " is outside header bounds",
                "thumbnails", entry.original_file_offset));
        }
        BinaryReader payload_reader;
        const Status payload_status = make_header_reader(
            reader, static_cast<std::uint64_t>(entry.original_file_offset), header_limit,
            "thumbnail-payload", kThumbnailPayloadHeaderSize, payload_reader);
        if (!payload_status) {
            return payload_status;
        }
        status = payload_reader.read_i32(entry.thumbnail.width);
        if (!status) {
            return status;
        }
        status = payload_reader.read_i32(entry.thumbnail.height);
        if (!status) {
            return status;
        }
        if (entry.thumbnail.width < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Thumbnail width is negative", "thumbnail-payload",
                                              entry.original_file_offset));
        }
        if (entry.thumbnail.height < 0) {
            entry.thumbnail.is_jpeg = true;
            if (entry.thumbnail.height == std::numeric_limits<std::int32_t>::min()) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Thumbnail height overflow", "thumbnail-payload"));
            }
            entry.thumbnail.height = -entry.thumbnail.height;
        }
        std::int32_t data_size = 0;
        status = payload_reader.read_i32(data_size);
        if (!status) {
            return status;
        }
        if (data_size < 0 ||
            static_cast<std::uint64_t>(data_size) > payload_reader.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Thumbnail data size is invalid/truncated",
                                              "thumbnail-payload", payload_reader.position() - 4));
        }
        const ValueResult<std::span<const std::uint8_t>> data =
            payload_reader.read_span(static_cast<std::uint64_t>(data_size));
        if (!data) {
            return std::unexpected(data.error());
        }
        entry.thumbnail.compressed_data.assign(data->begin(), data->end());
        entry.original_payload_offset = static_cast<std::uint64_t>(entry.original_file_offset);
        entry.original_payload_size =
            kThumbnailPayloadHeaderSize + static_cast<std::uint64_t>(data_size);
        entries.push_back(std::move(entry));
    }
    end_offset = offset + table_reader.position();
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
    std::vector<std::uint64_t> relative_offsets;
    relative_offsets.reserve(entries.size());
    for (const ThumbnailTableEntry& entry : entries) {
        relative_offsets.push_back(writer.size());
        writer.write_i32(entry.thumbnail.width);
        const std::int32_t encoded_height =
            entry.thumbnail.is_jpeg ? -entry.thumbnail.height : entry.thumbnail.height;
        writer.write_i32(encoded_height);
        if (entry.thumbnail.compressed_data.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Thumbnail image data too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.thumbnail.compressed_data.size()));
        writer.write_bytes(std::span<const std::uint8_t>(entry.thumbnail.compressed_data.data(),
                                                        entry.thumbnail.compressed_data.size()));
    }
    if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Thumbnail table too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const ThumbnailTableEntry& entry = entries[index];
        Status status = writer.write_fstring(entry.object_class_name);
        if (!status) {
            return status;
        }
        status = writer.write_fstring(entry.object_path_without_package_name);
        if (!status) {
            return status;
        }
        const std::uint64_t absolute_offset = section_file_offset + relative_offsets[index];
        if (absolute_offset > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Thumbnail payload offset exceeds int32",
                                              "thumbnails"));
        }
        writer.write_i32(static_cast<std::int32_t>(absolute_offset));
    }
    return {};
}

bool BitArray::get(std::int32_t index) const noexcept {
    if (index < 0 || index >= num_bits) {
        return false;
    }
    const std::size_t word_index = static_cast<std::size_t>(index) >> kBitWordShift;
    if (word_index >= words.size()) {
        return false;
    }
    return (words[word_index] &
            (1U << (static_cast<unsigned>(index) & kBitWordMask))) != 0U;
}

Status AssetRegistrySection::read(BinaryReader& reader, std::int32_t section_offset,
                                  const PackageFileVersion& versions, std::int32_t import_count,
                                  std::int32_t soft_package_count, const NameTable& names,
                                  std::uint64_t header_limit, const ParseLimits& limits,
                                  Diagnostics& diagnostics) {
    objects.clear();
    dependency = RegistryDependencyData{};
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    has_dependency_offset_field = false;
    dependency_data_offset = -1;
    if (!present) {
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "AssetRegistryDataOffset is negative", "asset-registry"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "asset-registry", kSectionCountFieldSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    if (versions.ue4_at_least(ue4_version::kAssetRegistryDependencyFlags)) {
        has_dependency_offset_field = true;
        Status status = section_reader.read_i64(dependency_data_offset);
        if (!status) {
            return status;
        }
    }
    std::int32_t object_count = 0;
    Status status = read_limited_count(section_reader, object_count, "asset-registry", limits);
    if (!status) {
        return status;
    }
    objects.reserve(static_cast<std::size_t>(object_count));
    for (std::int32_t index = 0; index < object_count; ++index) {
        RegistryObjectEntry entry;
        ValueResult<FString> path = section_reader.read_fstring(limits);
        if (!path) {
            return std::unexpected(path.error());
        }
        entry.object_path = std::move(*path);
        ValueResult<FString> class_name = section_reader.read_fstring(limits);
        if (!class_name) {
            return std::unexpected(class_name.error());
        }
        entry.object_class_name = std::move(*class_name);
        std::int32_t tag_count = 0;
        status = read_limited_count(section_reader, tag_count, "asset-registry", limits);
        if (!status) {
            return status;
        }
        entry.tags.reserve(static_cast<std::size_t>(tag_count));
        for (std::int32_t tag_index = 0; tag_index < tag_count; ++tag_index) {
            RegistryTag tag;
            ValueResult<FString> key = section_reader.read_fstring(limits);
            if (!key) {
                return std::unexpected(key.error());
            }
            tag.key = std::move(*key);
            ValueResult<FString> value = section_reader.read_fstring(limits);
            if (!value) {
                return std::unexpected(value.error());
            }
            tag.value = std::move(*value);
            entry.tags.push_back(std::move(tag));
        }
        objects.push_back(std::move(entry));
    }
    end_offset = offset + section_reader.position();

    if (has_dependency_offset_field && dependency_data_offset >= 0) {
        if (dependency_data_offset <= 0 ||
            static_cast<std::uint64_t>(dependency_data_offset) >= header_limit) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Asset registry DependencyDataOffset is outside header bounds",
                "asset-registry-dependencies", static_cast<std::uint64_t>(dependency_data_offset)));
        }
        BinaryReader dependency_reader;
        const Status dep_status = make_header_reader(
            reader, static_cast<std::uint64_t>(dependency_data_offset), header_limit,
            "asset-registry-dependencies", kBitArrayHeaderSize, dependency_reader);
        if (!dep_status) {
            return dep_status;
        }
        dependency.present = true;
        dependency.offset = static_cast<std::uint64_t>(dependency_data_offset);
        status = read_bit_array(dependency_reader, dependency.import_used_in_game, import_count,
                                "registry-import-used-in-game", limits, diagnostics);
        if (!status) {
            return status;
        }
        status = read_bit_array(dependency_reader, dependency.soft_package_used_in_game,
                                soft_package_count, "registry-soft-package-used-in-game", limits,
                                diagnostics);
        if (!status) {
            return status;
        }
        if (versions.ue5_at_least(ue5_version::kAssetRegistryPackageBuildDependencies)) {
            std::int32_t extra_count = 0;
            status = read_limited_count(dependency_reader, extra_count,
                                        "asset-registry-dependencies", limits);
            if (!status) {
                return status;
            }
            if (static_cast<std::uint64_t>(extra_count) >
                dependency_reader.remaining() / kExtraDependencyEntrySize) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "ExtraPackageDependencies exceeds remaining input",
                    "asset-registry-dependencies", dependency_reader.position()));
            }
            dependency.extra_package_dependencies.resize(static_cast<std::size_t>(extra_count));
            for (ExtraPackageDependency& extra : dependency.extra_package_dependencies) {
                status = dependency_reader.read_name_ref(extra.name);
                if (!status) {
                    return status;
                }
                status = dependency_reader.read_u32(extra.flags);
                if (!status) {
                    return status;
                }
                status = names.validate_reference(extra.name, limits);
                if (!status) {
                    return status;
                }
            }
        }
        dependency.end_offset = dependency.offset + dependency_reader.position();
    }
    return {};
}

Status AssetRegistrySection::write(BinaryWriter& writer, const PackageFileVersion& versions,
                                   std::uint64_t section_file_offset) const {
    BinaryWriter main_writer(writer.byte_swapped());
    if (has_dependency_offset_field) {
        main_writer.write_i64(dependency.present ? 0 : -1);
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
    Status status = write_bit_array(writer, dependency.import_used_in_game,
                                    "registry-import-used-in-game");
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
        writer.write_i32(
            static_cast<std::int32_t>(dependency.extra_package_dependencies.size()));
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
