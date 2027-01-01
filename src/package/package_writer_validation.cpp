// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer_validation.h"

#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/package_format_constants.h"
#include "package/package_object_class.h"

namespace libuasset {

namespace {

constexpr std::uint64_t GEndTagBytes = sizeof(std::uint32_t);
constexpr std::uint64_t GTrailerFooterBytes = kTrailerFooterSize;
constexpr std::uint64_t GInt32Max =
    static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
constexpr std::int64_t GAbsentResourceOffset = -1;

/** Creates a write-time validation error with a wire/value offset. */
Error write_validation_error(std::string message, std::string path = {},
                             std::uint64_t offset = 0U) {
    Error error = make_error(ErrorCategory::malformed_structure, std::move(message),
                             "package-writer", offset, std::move(path), {});
    error.no_output = true;
    return error;
}

/** Formats one custom-version GUID as a diagnostic path component. */
std::string custom_version_path(const Guid& key) {
    return std::string("custom-versions/") + key.to_string();
}

/** Computes the absolute offset of the custom-version container in summary bytes. */
std::uint64_t custom_version_container_offset(const PackageSummary& summary,
                                              std::uint64_t summary_offset) {
    constexpr std::int32_t kLegacyNoUE3 = -4;
    constexpr std::int32_t kFirstWithUE5 = -8;
    std::uint64_t cursor = summary_offset;
    cursor += 2U * sizeof(std::uint32_t); // package tag + raw LegacyFileVersion
    if (summary.versions.legacy_file_version != kLegacyNoUE3) {
        cursor += sizeof(std::uint32_t); // LegacyUE3Version
    }
    cursor += sizeof(std::uint32_t); // FileVersionUE4
    if (summary.versions.legacy_file_version <= kFirstWithUE5) {
        cursor += sizeof(std::uint32_t); // FileVersionUE5
    }
    cursor += sizeof(std::uint32_t); // FileVersionLicenseeUE
    if (summary.versions.ue5 >= ue5_version::kPackageSavedHash) {
        cursor += 20U + sizeof(std::uint32_t); // SavedHash + TotalHeaderSize
    }
    return cursor;
}

/** Computes the exact version-field offset for one custom-version entry. */
std::uint64_t custom_version_field_offset(const PackageSummary& summary, const Guid& key,
                                          std::uint64_t summary_offset) {
    constexpr std::int32_t kLegacyNoCustomVersions = -1;
    constexpr std::int32_t kLegacyTaggedCustomVersions = -2;
    constexpr std::int32_t kLegacyGuidOnlyThreshold = -6;
    std::uint64_t container = custom_version_container_offset(summary, summary_offset);
    const std::int32_t legacy = summary.versions.legacy_file_version;
    if (legacy == kLegacyNoCustomVersions || legacy > kLegacyTaggedCustomVersions) {
        return container;
    }
    container += sizeof(std::uint32_t); // entry count
    const std::vector<CustomVersionEntry> sorted = summary.custom_versions.sorted_entries();
    std::uint64_t entry_offset = container;
    for (const CustomVersionEntry& entry : sorted) {
        if (legacy <= kLegacyGuidOnlyThreshold) {
            if (entry.key == key) {
                return entry_offset + 16U;
            }
            entry_offset += 20U;
        } else if (legacy == kLegacyTaggedCustomVersions) {
            if (entry.key == key) {
                return entry_offset + 4U;
            }
            entry_offset += 8U;
        } else {
            if (entry.key == key) {
                return entry_offset + 16U;
            }
            entry_offset += 20U;
            BinaryWriter friendly_writer(false);
            const FString friendly =
                entry.has_friendly_name ? entry.friendly_name : FString::empty();
            (void)friendly_writer.write_fstring(friendly);
            entry_offset += friendly_writer.size();
        }
    }
    return container;
}

/** Checks one header section span lies inside the emitted header. */
Status check_span(const char* name, std::uint64_t offset, std::uint64_t size,
                  std::uint64_t header_size) {
    if (offset > header_size || size > header_size - offset) {
        return std::unexpected(write_validation_error(std::string("Final header section ") + name +
                                                          " lies outside TotalHeaderSize",
                                                      std::string("sections/") + name, offset));
    }
    return {};
}

} // namespace

void collect_writer_custom_version_usage(const Package& package, const HeaderBlobs& blobs,
                                         std::vector<UsedCustomVersion>& out) {
    out.clear();
    const auto record = [&](const Guid& key) {
        for (const UsedCustomVersion& existing : out) {
            if (existing.key == key) {
                return;
            }
        }
        const std::optional<std::int32_t> version = package.summary.custom_versions.version(key);
        UsedCustomVersion used;
        used.key = key;
        used.present = version.has_value();
        used.version = version.value_or(0);
        out.push_back(used);
    };
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const bool writes_soft_paths =
        (blobs.has_soft_paths_field && !package.soft_object_paths.entries.empty()) ||
        (blobs.has_metadata_field && !package.metadata.object_entries.empty() &&
         !(versions.ue5_at_least(ue5_version::kAddSoftObjectPathList) &&
           !package.soft_object_paths.entries.empty()));
    if (writes_soft_paths &&
        versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames)) {
        record(kFortniteMainBranchObjectVersionKey);
    }
    bool writes_gatherable_contexts = false;
    if (blobs.has_gatherable_field) {
        for (const GatherableTextData& entry : package.gatherable_text.entries) {
            if (!entry.contexts.empty()) {
                writes_gatherable_contexts = true;
                break;
            }
        }
    }
    if (writes_gatherable_contexts) {
        record(kFortniteMainBranchObjectVersionKey);
    }
}

Status validate_used_custom_versions(const PackageSummary& finalized,
                                     const std::vector<UsedCustomVersion>& used,
                                     std::uint64_t summary_offset) {
    for (const UsedCustomVersion& item : used) {
        const std::optional<std::int32_t> final_version =
            finalized.custom_versions.version(item.key);
        if (item.present && !final_version.has_value()) {
            Error error =
                make_error(ErrorCategory::preservation,
                           "A custom version query was lost before final summary serialization",
                           "custom-versions", summary_offset,
                           "The used custom version entry is missing from the finalized summary",
                           "used-version-present");
            error.path = custom_version_path(item.key);
            error.limit = "present-in-final-summary";
            error.custom_version = CustomVersionContext{};
            return std::unexpected(std::move(error));
        }
        if (!final_version.has_value()) {
            continue;
        }
        if (!item.present) {
            return std::unexpected(write_validation_error(
                "A custom version entry appeared after serialization queried it",
                custom_version_path(item.key),
                custom_version_field_offset(finalized, item.key, summary_offset)));
        }
        if (*final_version != item.version) {
            Error error = make_error(
                ErrorCategory::preservation,
                "A custom version value changed after serialization queried it", "custom-versions",
                custom_version_field_offset(finalized, item.key, summary_offset),
                custom_version_path(item.key), "stable-during-serialization");
            error.no_output = true;
            return std::unexpected(std::move(error));
        }
        const Status version_status = validate_custom_version(item.key, *final_version, nullptr);
        if (!version_status) {
            return version_status;
        }
    }
    return {};
}

Status validate_final_write_invariants(const Package& package, const PackageSummary& summary,
                                       const ExportTable& final_exports,
                                       const HeaderOffsets& offsets, const HeaderBlobs& blobs,
                                       std::span<const std::uint8_t> output,
                                       const FinalWriteGeometry& geometry,
                                       const std::vector<UsedCustomVersion>& used_custom_versions) {
    Diagnostics diagnostics;
    const Status custom = validate_custom_version_container(summary.custom_versions, diagnostics);
    if (!custom) {
        Error error = custom.error();
        if (!error.has_offset) {
            error.offset = custom_version_container_offset(summary, 0U);
            error.has_offset = true;
        }
        error.no_output = true;
        return std::unexpected(std::move(error));
    }
    const Status used_status =
        validate_used_custom_versions(summary, used_custom_versions, package.summary_range.offset);
    if (!used_status) {
        return used_status;
    }
    const std::uint64_t export_row_wire_size =
        final_exports.empty() ? 0U : blobs.exports_placeholder.size() / final_exports.size();
    const auto export_field_offset = [&](std::size_t index, std::uint64_t field_offset) {
        return offsets.export_offset + index * export_row_wire_size + field_offset;
    };
    for (std::size_t index = 0U; index < final_exports.size(); ++index) {
        const ExportEntry& entry = final_exports[index];
        if (!resolve_name_ref(package, entry.object_name).has_value()) {
            return std::unexpected(
                write_validation_error("Final export references an out-of-range object name",
                                       "export[" + std::to_string(index) + "].ObjectName",
                                       export_field_offset(index, 0U)));
        }
        if (entry.class_index == 0) {
            const ValueResult<std::string> path =
                resolve_object_path(package, static_cast<std::int32_t>(index + 1U), {});
            if (!path || (!package_ascii_name_equal(*path, "/Script/CoreUObject.Class") &&
                          !package_ascii_name_equal(*path, "Class"))) {
                return std::unexpected(write_validation_error(
                    "Export has ClassIndex 0 but does not resolve to the UClass object class",
                    "export[" + std::to_string(index) + "].ClassIndex",
                    export_field_offset(index, 0U)));
            }
        }
    }
    if (summary.data_resource_offset != GAbsentResourceOffset) {
        return std::unexpected(write_validation_error(
            "DataResourceOffset must be the -1 absent sentinel for uncooked writes",
            "summary.data_resource_offset",
            package.summary_range.end >= sizeof(std::uint32_t)
                ? package.summary_range.end - sizeof(std::uint32_t)
                : 0U));
    }
    if (summary.total_header_size < 0 ||
        static_cast<std::uint64_t>(summary.total_header_size) != offsets.total_header_size ||
        offsets.total_header_size > output.size() || offsets.total_header_size > GInt32Max) {
        return std::unexpected(
            write_validation_error("Final TotalHeaderSize does not match the assembled header",
                                   "summary.total_header_size",
                                   summary.has_saved_hash ? summary.saved_hash_offset + 20U : 0U));
    }
    if (summary.name_count != static_cast<std::int32_t>(package.names.size()) ||
        summary.import_count != static_cast<std::int32_t>(package.imports.size()) ||
        summary.export_count != static_cast<std::int32_t>(final_exports.size())) {
        return std::unexpected(write_validation_error(
            "Final summary table counts disagree with emitted tables", "summary.counts",
            package.summary_range.end >= 4U * sizeof(std::uint32_t)
                ? package.summary_range.end - 4U * sizeof(std::uint32_t)
                : 0U));
    }
    if (package.depends_map.present) {
        if (package.depends_map.export_dependencies.size() != final_exports.size()) {
            return std::unexpected(
                write_validation_error("Final DependsMap array count does not match ExportCount",
                                       "depends-map", offsets.depends_offset));
        }
        for (std::size_t export_index = 0U; export_index < final_exports.size(); ++export_index) {
            for (std::int32_t dependency : package.depends_map.export_dependencies[export_index]) {
                if (dependency == 0) {
                    return std::unexpected(
                        write_validation_error("Final DependsMap entry is a null package index",
                                               "depends-map", offsets.depends_offset));
                }
                const Status dependency_status =
                    validate_package_index(dependency, summary.export_count, summary.import_count,
                                           "dependency", offsets.depends_offset);
                if (!dependency_status) {
                    Error error = dependency_status.error();
                    error.section = "depends-map";
                    error.offset = offsets.depends_offset;
                    error.has_offset = true;
                    error.no_output = true;
                    return std::unexpected(std::move(error));
                }
            }
        }
    }
    const std::uint64_t header_size = offsets.total_header_size;
    Status status = check_span("name", offsets.name_offset, blobs.names.size(), header_size);
    if (!status) {
        return status;
    }
    status =
        check_span("export", offsets.export_offset, blobs.exports_placeholder.size(), header_size);
    if (!status) {
        return status;
    }
    if (blobs.has_soft_paths_field) {
        status = check_span("soft-paths", offsets.soft_path_offset, blobs.soft_paths.size(),
                            header_size);
    } else if (!status) {
        return status;
    } else if (!blobs.soft_paths.empty()) {
        status = std::unexpected(write_validation_error("Soft-path span absent", "soft-paths"));
    }
    if (!status) {
        return status;
    }
    if (blobs.has_gatherable_field) {
        status = check_span("gatherable", offsets.gatherable_offset, blobs.gatherable.size(),
                            header_size);
    } else if (!status) {
        return status;
    } else if (!blobs.gatherable.empty()) {
        status = std::unexpected(write_validation_error("Gatherable span absent", "gatherable"));
    }
    if (!status) {
        return status;
    }
    if (blobs.has_metadata_field) {
        status =
            check_span("metadata", offsets.metadata_offset, blobs.metadata.size(), header_size);
    } else if (!status) {
        return status;
    } else if (!blobs.metadata.empty()) {
        status = std::unexpected(write_validation_error("Metadata span absent", "metadata"));
    }
    if (!status) {
        return status;
    }
    status = check_span("import", offsets.import_offset, blobs.imports.size(), header_size);
    if (!status) {
        return status;
    }
    if (blobs.has_registry) {
        status = check_span("registry", offsets.registry_offset, blobs.registry_placeholder.size(),
                            header_size);
    } else if (!status) {
        return status;
    } else if (!blobs.registry_placeholder.empty()) {
        status = std::unexpected(write_validation_error("Registry span absent", "registry"));
    }
    if (!status) {
        return status;
    }
    if (blobs.has_thumbnail) {
        status = check_span("thumbnail", offsets.thumbnail_offset,
                            blobs.thumbnail_placeholder.size(), header_size);
    } else if (!status) {
        return status;
    } else if (!blobs.thumbnail_placeholder.empty()) {
        status = std::unexpected(write_validation_error("Thumbnail span absent", "thumbnail"));
    }
    if (!status) {
        return status;
    }
    if (blobs.has_world_tile) {
        status = check_span("world-tile", offsets.world_tile_offset, blobs.world_tile.size(),
                            header_size);
    } else if (!status) {
        return status;
    } else if (!blobs.world_tile.empty()) {
        status = std::unexpected(write_validation_error("World tile span absent", "world-tile"));
    }
    if (!status) {
        return status;
    }
    if (package.offset_table.present &&
        (summary.legacy_unpacked.offset_table_offset < 0 ||
         offsets.offset_table_offset !=
             static_cast<std::uint64_t>(summary.legacy_unpacked.offset_table_offset) ||
         offsets.offset_table_offset > header_size ||
         offsets.offset_table_size > header_size - offsets.offset_table_offset)) {
        return std::unexpected(
            write_validation_error("Final offset table placement disagrees with the summary",
                                   "offset-table", offsets.offset_table_offset));
    }
    if (geometry.exports_start < header_size || geometry.bulk_start < geometry.exports_start ||
        geometry.bulk_start > geometry.end_tag_offset || geometry.end_tag_offset > output.size() ||
        GEndTagBytes > output.size() - geometry.end_tag_offset) {
        return std::unexpected(write_validation_error("Final body geometry is inconsistent",
                                                      "package-writer", geometry.end_tag_offset));
    }
    BinaryWriter tag_writer(package.byte_swapped);
    tag_writer.write_u32(kPackageFileTag);
    if (!std::ranges::equal(tag_writer.view(),
                            output.subspan(static_cast<std::size_t>(geometry.end_tag_offset),
                                           static_cast<std::size_t>(GEndTagBytes)))) {
        return std::unexpected(write_validation_error("Final package end tag bytes are invalid",
                                                      "end-tag", geometry.end_tag_offset));
    }
    std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
    const bool stores_script =
        summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
    for (std::size_t export_index = 0U; export_index < final_exports.size(); ++export_index) {
        const ExportEntry& entry = final_exports[export_index];
        const std::string export_path = "export-table.export[" + std::to_string(export_index) + "]";
        if (entry.serial_offset < 0 || entry.serial_size < 0) {
            return std::unexpected(
                write_validation_error("Final export has a negative offset or size", export_path,
                                       export_field_offset(export_index, 0U)));
        }
        const std::uint64_t start = static_cast<std::uint64_t>(entry.serial_offset);
        const std::uint64_t size = static_cast<std::uint64_t>(entry.serial_size);
        if (start < header_size || start > geometry.bulk_start ||
            size > geometry.bulk_start - start) {
            return std::unexpected(
                write_validation_error("Final export range lies outside the export payload region",
                                       export_path + ".SerialOffset", start));
        }
        if (stores_script) {
            if (entry.script_serialization_start_offset < 0 ||
                entry.script_serialization_end_offset < entry.script_serialization_start_offset ||
                static_cast<std::uint64_t>(entry.script_serialization_end_offset) > size) {
                return std::unexpected(write_validation_error(
                    "Final export script range is outside SerialSize",
                    export_path + ".ScriptSerialization",
                    export_field_offset(export_index, export_row_wire_size > 16U
                                                          ? export_row_wire_size - 16U
                                                          : 0U)));
            }
        } else if (entry.script_serialization_start_offset != 0 ||
                   entry.script_serialization_end_offset != 0) {
            return std::unexpected(write_validation_error(
                "Final export stores script offsets in unversioned mode",
                export_path + ".ScriptSerialization", export_field_offset(export_index, 0U)));
        }
        ranges.emplace_back(start, start + size);
    }
    std::ranges::sort(ranges);
    for (std::size_t index = 1U; index < ranges.size(); ++index) {
        if (ranges[index].first < ranges[index - 1U].second) {
            return std::unexpected(write_validation_error("Final export payload ranges overlap",
                                                          "export-table.payloads",
                                                          ranges[index].first));
        }
    }
    const std::uint64_t after_tag = geometry.end_tag_offset + GEndTagBytes;
    if (geometry.output_trailer) {
        if (geometry.payload_toc_offset < 0 ||
            static_cast<std::uint64_t>(geometry.payload_toc_offset) != after_tag ||
            after_tag + GTrailerFooterBytes > output.size()) {
            return std::unexpected(write_validation_error(
                "Final trailer does not begin immediately after the package end tag", "trailer",
                after_tag));
        }
        const std::size_t footer_offset = output.size() - GTrailerFooterBytes;
        BinaryReader footer_reader(output.subspan(footer_offset), package.byte_swapped);
        std::uint64_t footer_magic = 0U;
        std::uint64_t trailer_length = 0U;
        std::uint32_t package_tag = 0U;
        if (!footer_reader.read_u64(footer_magic) || !footer_reader.read_u64(trailer_length) ||
            !footer_reader.read_u32(package_tag) || footer_magic != kTrailerFooterMagic ||
            package_tag != kPackageFileTag || trailer_length != output.size() - after_tag) {
            return std::unexpected(write_validation_error("Final trailer footer is invalid",
                                                          "trailer-footer", footer_offset));
        }
    } else if (geometry.payload_toc_offset > 0 || output.size() != after_tag) {
        return std::unexpected(write_validation_error(
            "Output has trailing bytes without a valid package trailer", "end-tag", after_tag));
    }
    return {};
}

} // namespace libuasset
