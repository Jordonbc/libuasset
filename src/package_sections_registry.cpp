#include "package_sections.h"

#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "package_script_span.h"
#include "package.h"
#include "package_validation.h"
#include "package_writer.h"
#include "section_parse_util.h"
#include "section_util.h"

namespace libuasset {

namespace {

/** Uncooked packages have neither a summary preload list nor per-export preload blocks. */
constexpr std::int32_t kNoPreloadDependency = -1;

/** Minimum size of a section beginning with a single int32 count. */
constexpr std::uint64_t kSectionCountFieldSize = 4U;
/** Fixed header size of a thumbnail payload: width, height and data size. */
constexpr std::uint64_t kThumbnailPayloadHeaderSize = 12U;
/** Minimum size of a TBitArray header: bit count and word count. */
constexpr std::uint64_t kBitArrayHeaderSize = 8U;
/** Serialized size of one extra package dependency entry: name ref and flags. */
constexpr std::uint64_t kExtraDependencyEntrySize = 12U;
/** Minimum serialized size of one registry object entry: two FString lengths and tag count. */
constexpr std::uint64_t kMinimumRegistryObjectSize = 12U;
/** Minimum serialized size of one registry tag: key and value FString lengths. */
constexpr std::uint64_t kMinimumRegistryTagSize = 8U;
/** Bit index shift used to address a 32-bit word. */
constexpr unsigned kBitWordShift = 5U;
/** Bit index mask selecting the bit within a 32-bit word. */
constexpr unsigned kBitWordMask = 31U;
/** Sentinel for an absent registry dependency record offset. */
constexpr std::int64_t kAbsentDependencyOffset = -1;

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
        Status status = validate_writer_name_ref(names, path.package_name,
                                                 "soft object path package name");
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
    if (package.summary.preload_dependency_count != kNoPreloadDependency ||
        !package.preload_dependencies.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "A new uncooked package requires PreloadDependencyCount = -1 and no preload entries; "
            "no output was produced", "preload-dependencies"));
    }
    const std::uint64_t export_count_u64 = package.exports.entries().size();
    const std::uint64_t import_count_u64 = package.imports.entries().size();
    if (export_count_u64 >
            static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) ||
        import_count_u64 >
            static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Import/export table exceeds int32 count range",
                                          "write-validation"));
    }
    const std::int32_t export_count = static_cast<std::int32_t>(export_count_u64);
    const std::int32_t import_count = static_cast<std::int32_t>(import_count_u64);
    const VersionView view(package.summary.versions, package.summary.custom_versions);
    const NameTable& names = package.names;

    for (std::size_t index = 0; index < package.exports.entries().size(); ++index) {
        const ExportEntry& entry = package.exports.entries()[index];
        if (entry.template_index != 0) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export " + std::to_string(index) +
                    ": TemplateIndex must be 0 for a newly authored uncooked export; no output was produced",
                "export-table"));
        }
        if (entry.first_export_dependency != kNoPreloadDependency ||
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
        const auto payload_size = entry.serial_size < 0
                                      ? 0U
                                      : static_cast<std::uint64_t>(entry.serial_size);
        if (const char* problem = export_script_span_error(
                view.ue5_at_least(ue5_version::kScriptSerializationOffset),
                entry.script_serialization_start_offset,
                entry.script_serialization_end_offset, payload_size)) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export " + std::to_string(index) + ": " + problem, "write-validation"));
        }
    }
    for (const ImportEntry& entry : package.imports.entries()) {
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
        if (package.depends_map.export_dependencies.size() != package.exports.entries().size()) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "DependsMap entry count does not match ExportCount", "write-validation"));
        }
        for (const std::vector<std::int32_t>& dependencies :
             package.depends_map.export_dependencies) {
            for (std::int32_t dependency : dependencies) {
                status = validate_package_index(dependency, export_count, import_count,
                                                "DependsMap entry", 0);
                if (!status) {
                    return status;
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
                                              "thumbnail-payload",
                                              payload_reader.position() - kSectionCountFieldSize));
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
    dependency_data_offset = kAbsentDependencyOffset;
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
    if (static_cast<std::uint64_t>(object_count) >
        section_reader.remaining() / kMinimumRegistryObjectSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Asset registry object count exceeds remaining input",
                                          "asset-registry", section_reader.position()));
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
        if (static_cast<std::uint64_t>(tag_count) >
            section_reader.remaining() / kMinimumRegistryTagSize) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Asset registry tag count exceeds remaining input",
                                              "asset-registry", section_reader.position()));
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
        main_writer.write_i64(dependency.present ? 0 : kAbsentDependencyOffset);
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
