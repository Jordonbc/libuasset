#include "package_summary.hpp"

#include <limits>

#include "blake3.hpp"

namespace libuasset {

namespace {

Status read_array_count(BinaryReader& reader, std::int32_t& count, std::uint64_t element_size,
                        const ParseLimits& limits, std::string_view section) {
    const Status status = reader.read_i32(count);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Negative array count in " + std::string(section),
                                          std::string(section), reader.position() - 4));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Array count exceeds configured limit in " +
                                              std::string(section),
                                          std::string(section), reader.position() - 4));
    }
    if (element_size > 0) {
        const std::uint64_t count_u = static_cast<std::uint64_t>(count);
        if (count_u > reader.remaining() / element_size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Array elements exceed remaining input in " +
                                                  std::string(section),
                                              std::string(section), reader.position()));
        }
    }
    return {};
}

Status validate_non_negative_offset(std::int32_t offset, std::string_view field) {
    if (offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string("Negative ") + std::string(field) + " " +
                                              std::to_string(offset),
                                          std::string(field)));
    }
    return {};
}

std::string hex_u32(std::uint32_t value) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out = "00000000";
    for (int index = 7; index >= 0; --index) {
        out[static_cast<std::size_t>(7 - index)] = kDigits[(value >> (index * 4)) & 0xFU];
    }
    return out;
}

} // namespace

PackageSummary make_default_summary() {
    PackageSummary summary;
    summary.tag = kPackageFileTag;
    summary.byte_swapped = false;
    summary.raw_legacy_file_version = kCurrentLegacyFileVersion;
    summary.legacy_unpacked = LegacyFileVersionUnpacked{};
    summary.versions = PackageFileVersion{};
    summary.has_saved_hash = true;
    summary.saved_hash.fill(0);
    summary.has_legacy_guid = false;
    summary.has_persistent_guid = true;
    summary.has_owner_persistent_guid = false;
    summary.package_name = FString::empty();
    summary.localization_id = FString::empty();
    summary.compatible_with_engine_version = EngineVersion{};
    summary.saved_by_engine_version = EngineVersion{};
    summary.has_saved_by_engine_version = true;
    summary.has_compatible_with_engine_version = true;
    summary.preload_dependency_count = -1;
    summary.payload_toc_offset = -1;
    summary.data_resource_offset = -1;
    summary.name_count = 0;
    summary.export_count = 0;
    summary.import_count = 0;
    summary.generation_count = 0;
    summary.names_referenced_from_export_data_count = 0;
    return summary;
}

ValueResult<PackageSummary> read_package_summary(BinaryReader& reader, const ParseLimits& limits,
                                                 const SummaryReadOptions& options) {
    PackageSummary summary;
    std::uint32_t raw_tag = 0;
    Status status = reader.read_u32(raw_tag);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (raw_tag == kPackageFileTag) {
        summary.byte_swapped = false;
        summary.tag = kPackageFileTag;
    } else if (raw_tag == kPackageFileTagSwapped) {
        summary.byte_swapped = true;
        summary.tag = kPackageFileTag;
        reader.set_byte_swapped(true);
    } else {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_container,
            "Invalid package magic 0x" + std::to_string(raw_tag) +
                "; input is not a supported package" +
                (options.source_name.empty() ? std::string() : " (" + options.source_name + ")"),
            "summary", 0));
    }

    status = reader.read_i32(summary.raw_legacy_file_version);
    if (!status) {
        return std::unexpected(status.error());
    }
    ValueResult<LegacyFileVersionUnpacked> unpacked =
        unpack_legacy_file_version(summary.raw_legacy_file_version);
    if (!unpacked) {
        return std::unexpected(unpacked.error());
    }
    summary.legacy_unpacked = *unpacked;
    summary.versions.legacy_file_version = summary.legacy_unpacked.legacy_file_version;
    if (summary.versions.legacy_file_version >= 0) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "LegacyFileVersion " + std::to_string(summary.versions.legacy_file_version) +
                " is a legacy pre-UE4 package format and is unsupported",
            "summary", 4));
    }
    if (summary.versions.legacy_file_version < kOldestSupportedLegacyFileVersion) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "LegacyFileVersion " + std::to_string(summary.versions.legacy_file_version) +
                " is newer than supported format generation -9",
            "summary", 4));
    }

    summary.versions.legacy_ue3_field_present = summary.versions.legacy_file_version != -4;
    if (summary.versions.legacy_ue3_field_present) {
        status = reader.read_i32(summary.versions.legacy_ue3_version);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else {
        summary.versions.legacy_ue3_version = 0;
    }

    status = reader.read_i32(summary.versions.ue4);
    if (!status) {
        return std::unexpected(status.error());
    }
    summary.versions.ue5_field_present = summary.versions.legacy_file_version <= -8;
    if (summary.versions.ue5_field_present) {
        status = reader.read_i32(summary.versions.ue5);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else {
        summary.versions.ue5 = 0;
    }
    status = reader.read_i32(summary.versions.licensee);
    if (!status) {
        return std::unexpected(status.error());
    }

    // Early-exit version contract from Specifications/03-Package-Summary.md
    // section 2 and Specifications/04-Versioning.md section 7.
    if (summary.versions.is_unversioned_native()) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_unversioned,
            "All stored global versions are zero (unversioned-native package); unsupported",
            "summary", 12));
    }
    if (summary.versions.ue4 < ue4_version::kOldestLoadable) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE4 " + std::to_string(summary.versions.ue4) +
                " is below oldest loadable version 214",
            "summary", 12));
    }
    if (summary.versions.ue4 > kMaxSupportedUE4Version) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE4 " + std::to_string(summary.versions.ue4) +
                " is newer than supported 522",
            "summary", 12));
    }
    if (summary.versions.ue5_field_present &&
        ((summary.versions.ue5 != 0 && summary.versions.ue5 < kFirstUE5Version) ||
         summary.versions.ue5 > kMaxSupportedUE5Version)) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE5 " + std::to_string(summary.versions.ue5) +
                " is outside supported range 1000..1018",
            "summary", 16));
    }
    if (summary.versions.licensee > kMaxSupportedLicenseeVersion) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "FileVersionLicenseeUE " + std::to_string(summary.versions.licensee) +
                " is newer than supported stock version 0",
            "summary"));
    }

    const bool saved_hash_gate = summary.versions.ue5 >= ue5_version::kPackageSavedHash;
    summary.has_saved_hash = saved_hash_gate;
    if (saved_hash_gate) {
        summary.saved_hash_offset = reader.position();
        const ValueResult<std::span<const std::uint8_t>> hash_bytes = reader.read_span(20);
        if (!hash_bytes) {
            return std::unexpected(hash_bytes.error());
        }
        for (std::size_t index = 0; index < 20; ++index) {
            summary.saved_hash[index] = (*hash_bytes)[index];
        }
        status = reader.read_i32(summary.total_header_size);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    status = summary.custom_versions.read(reader, summary.versions.legacy_file_version, limits);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (!saved_hash_gate) {
        status = reader.read_i32(summary.total_header_size);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    const VersionView versions(summary.versions, summary.custom_versions);
    if (versions.ue5_at_least(ue5_version::kPackageSavedHash) != saved_hash_gate) {
        return std::unexpected(make_error(
            ErrorCategory::internal_error, "SavedHash gate inconsistency", "summary"));
    }

    ValueResult<FString> package_name = reader.read_fstring(limits);
    if (!package_name) {
        return std::unexpected(package_name.error());
    }
    summary.package_name = std::move(*package_name);

    status = reader.read_u32(summary.package_flags);
    if (!status) {
        return std::unexpected(status.error());
    }
    if ((summary.package_flags & package_flags::kUnversionedProperties) != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_unversioned,
            "PackageFlags contains PKG_UnversionedProperties (0x00002000); unsupported",
            "summary"));
    }
    const std::uint32_t cooked_flags =
        summary.package_flags &
        (package_flags::kCooked | package_flags::kFilterEditorOnly | package_flags::kLoadUncooked |
         package_flags::kCookGenerated);
    if (cooked_flags != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_cooked,
            "PackageFlags contains unsupported cooked/filtered bits 0x" +
                hex_u32(cooked_flags),
            "summary"));
    }

    status = reader.read_i32(summary.name_count);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = reader.read_i32(summary.name_offset);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (versions.ue5_at_least(ue5_version::kAddSoftObjectPathList)) {
        status = reader.read_i32(summary.soft_object_paths_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(summary.soft_object_paths_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (!summary.is_filter_editor_only() &&
        versions.ue4_at_least(ue4_version::kLocalizationId)) {
        ValueResult<FString> localization = reader.read_fstring(limits);
        if (!localization) {
            return std::unexpected(localization.error());
        }
        summary.localization_id = std::move(*localization);
    }

    if (versions.ue4_at_least(ue4_version::kSerializeTextInPackages)) {
        status = reader.read_i32(summary.gatherable_text_data_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(summary.gatherable_text_data_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    status = reader.read_i32(summary.export_count);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = reader.read_i32(summary.export_offset);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = reader.read_i32(summary.import_count);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = reader.read_i32(summary.import_offset);
    if (!status) {
        return std::unexpected(status.error());
    }

    if (versions.ue5_at_least(ue5_version::kVerseCells)) {
        status = reader.read_i32(summary.cell_export_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(summary.cell_export_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(summary.cell_import_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(summary.cell_import_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (versions.ue5_at_least(ue5_version::kMetadataSerializationOffset)) {
        status = reader.read_i32(summary.metadata_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    status = reader.read_i32(summary.depends_offset);
    if (!status) {
        return std::unexpected(status.error());
    }

    if (versions.ue4_at_least(ue4_version::kSoftPackageReferences)) {
        status = reader.read_i32(summary.soft_package_references_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(summary.soft_package_references_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (versions.ue4_at_least(ue4_version::kSearchableNames)) {
        status = reader.read_i32(summary.searchable_names_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    status = reader.read_i32(summary.thumbnail_table_offset);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (versions.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        status = reader.read_i32(summary.import_type_hierarchies_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(summary.import_type_hierarchies_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (!saved_hash_gate) {
        summary.has_legacy_guid = true;
        status = reader.read_guid(summary.legacy_guid);
        if (!status) {
            return std::unexpected(status.error());
        }
        summary.saved_hash.fill(0);
        const std::uint32_t legacy_words[4] = {summary.legacy_guid.a, summary.legacy_guid.b,
                                               summary.legacy_guid.c, summary.legacy_guid.d};
        for (std::size_t word = 0; word < 4; ++word) {
            for (std::size_t byte = 0; byte < 4; ++byte) {
                summary.saved_hash[word * 4 + byte] = static_cast<std::uint8_t>(
                    (legacy_words[word] >> (byte * 8)) & 0xFFU);
            }
        }
    }

    if (!summary.is_filter_editor_only() &&
        versions.ue4_at_least(ue4_version::kPackageOwner)) {
        summary.has_persistent_guid = true;
        status = reader.read_guid(summary.persistent_guid);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (versions.ue4 < ue4_version::kNonOuterPackageImport) {
            summary.has_owner_persistent_guid = true;
            status = reader.read_guid(summary.owner_persistent_guid);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    } else {
        summary.persistent_guid.a = static_cast<std::uint32_t>(summary.saved_hash[0]) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[1]) << 8) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[2]) << 16) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[3]) << 24);
        summary.persistent_guid.b = static_cast<std::uint32_t>(summary.saved_hash[4]) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[5]) << 8) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[6]) << 16) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[7]) << 24);
        summary.persistent_guid.c = static_cast<std::uint32_t>(summary.saved_hash[8]) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[9]) << 8) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[10]) << 16) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[11]) << 24);
        summary.persistent_guid.d = static_cast<std::uint32_t>(summary.saved_hash[12]) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[13]) << 8) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[14]) << 16) |
                                    (static_cast<std::uint32_t>(summary.saved_hash[15]) << 24);
    }

    status = reader.read_i32(summary.generation_count);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (summary.generation_count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "GenerationCount is negative", "summary"));
    }
    if (static_cast<std::uint64_t>(summary.generation_count) > limits.max_section_entries ||
        static_cast<std::uint64_t>(summary.generation_count) > reader.remaining() / 8U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Generation records exceed remaining input", "summary"));
    }
    summary.generations.resize(static_cast<std::size_t>(summary.generation_count));
    for (GenerationInfo& generation : summary.generations) {
        status = reader.read_i32(generation.export_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(generation.name_count);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (versions.ue4_at_least(ue4_version::kEngineVersionObject)) {
        ValueResult<EngineVersion> saved = reader.read_engine_version(limits);
        if (!saved) {
            return std::unexpected(saved.error());
        }
        summary.has_saved_by_engine_version = true;
        summary.saved_by_engine_version = std::move(*saved);
        if (versions.ue4_at_least(ue4_version::kCompatibleEngineVersion)) {
            ValueResult<EngineVersion> compatible = reader.read_engine_version(limits);
            if (!compatible) {
                return std::unexpected(compatible.error());
            }
            summary.has_compatible_with_engine_version = true;
            summary.compatible_with_engine_version = std::move(*compatible);
        } else {
            summary.has_compatible_with_engine_version = true;
            summary.compatible_with_engine_version = summary.saved_by_engine_version;
        }
    } else {
        summary.has_legacy_engine_changelist = true;
        status = reader.read_i32(summary.engine_changelist);
        if (!status) {
            return std::unexpected(status.error());
        }
        summary.has_saved_by_engine_version = false;
        summary.has_compatible_with_engine_version = false;
    }

    status = reader.read_u32(summary.compression_flags);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (summary.compression_flags != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_compression,
            "Legacy package-level CompressionFlags is nonzero (" +
                std::to_string(summary.compression_flags) +
                "); supported packages use 0 and the specification does not enumerate valid compression masks",
            "summary"));
    }
    std::int32_t compressed_chunk_count = 0;
    status = read_array_count(reader, compressed_chunk_count, 16, limits, "compressed-chunks");
    if (!status) {
        return std::unexpected(status.error());
    }
    if (compressed_chunk_count != 0) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_compression,
            "Non-empty legacy CompressedChunks array is unsupported", "summary"));
    }

    status = reader.read_u32(summary.package_source);
    if (!status) {
        return std::unexpected(status.error());
    }

    std::int32_t cook_count = 0;
    status = read_array_count(reader, cook_count, 4, limits, "additional-packages-to-cook");
    if (!status) {
        return std::unexpected(status.error());
    }
    summary.additional_packages_to_cook.reserve(static_cast<std::size_t>(cook_count));
    for (std::int32_t index = 0; index < cook_count; ++index) {
        ValueResult<FString> entry = reader.read_fstring(limits);
        if (!entry) {
            return std::unexpected(entry.error());
        }
        summary.additional_packages_to_cook.push_back(std::move(*entry));
    }

    if (summary.versions.legacy_file_version > -7) {
        summary.has_num_texture_allocations = true;
        status = reader.read_i32(summary.num_texture_allocations);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    status = reader.read_i32(summary.asset_registry_data_offset);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = reader.read_i64(summary.bulk_data_start_offset);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (versions.ue4_at_least(ue4_version::kWorldLevelInfo)) {
        status = reader.read_i32(summary.world_tile_info_data_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (versions.ue4_at_least(ue4_version::kChunkIdsArray)) {
        std::int32_t chunk_count = 0;
        status = read_array_count(reader, chunk_count, 4, limits, "chunk-ids");
        if (!status) {
            return std::unexpected(status.error());
        }
        summary.chunk_ids.resize(static_cast<std::size_t>(chunk_count));
        for (std::int32_t& chunk_id : summary.chunk_ids) {
            status = reader.read_i32(chunk_id);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    } else if (versions.ue4_at_least(ue4_version::kAddedChunkId)) {
        summary.has_legacy_chunk_id = true;
        status = reader.read_i32(summary.legacy_chunk_id);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (summary.legacy_chunk_id < 0) {
            summary.chunk_ids.clear();
        } else {
            summary.chunk_ids.push_back(summary.legacy_chunk_id);
        }
    }

    if (versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
        status = reader.read_i32(summary.preload_dependency_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(summary.preload_dependency_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else {
        summary.preload_dependency_count = -1;
    }

    if (versions.ue5_at_least(ue5_version::kNamesReferencedFromExportData)) {
        status = reader.read_i32(summary.names_referenced_from_export_data_count);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else {
        summary.names_referenced_from_export_data_count = summary.name_count;
    }
    if (versions.ue5_at_least(ue5_version::kPayloadToc)) {
        status = reader.read_i64(summary.payload_toc_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else {
        summary.payload_toc_offset = -1;
    }
    if (versions.ue5_at_least(ue5_version::kDataResources)) {
        status = reader.read_i32(summary.data_resource_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else {
        summary.data_resource_offset = -1;
    }

    summary.summary_end_offset = reader.position();

    if (summary.data_resource_offset >= 0) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_cooked,
            "DataResourceOffset is non-negative (" +
                std::to_string(summary.data_resource_offset) +
                "), indicating a cooked-only data resource table",
            "summary", summary.summary_end_offset));
    }

    return summary;
}

Status write_package_summary(BinaryWriter& writer, const PackageSummary& summary,
                             std::uint64_t* saved_hash_offset) {
    writer.write_u32(kPackageFileTag);

    ValueResult<std::int32_t> raw_legacy =
        pack_legacy_file_version(summary.versions.legacy_file_version,
                                 summary.legacy_unpacked.offset_table_offset);
    if (!raw_legacy) {
        return std::unexpected(raw_legacy.error());
    }
    writer.write_i32(*raw_legacy);

    if (summary.versions.legacy_file_version != -4) {
        writer.write_i32(summary.versions.legacy_ue3_version);
    }
    writer.write_i32(summary.versions.ue4);
    if (summary.versions.legacy_file_version <= -8) {
        writer.write_i32(summary.versions.ue5);
    }
    writer.write_i32(summary.versions.licensee);

    const bool saved_hash_gate = summary.versions.ue5 >= ue5_version::kPackageSavedHash;
    if (saved_hash_gate) {
        if (saved_hash_offset != nullptr) {
            *saved_hash_offset = writer.size();
        }
        writer.write_bytes(std::span<const std::uint8_t>(summary.saved_hash.data(),
                                                        summary.saved_hash.size()));
        writer.write_i32(summary.total_header_size);
    }

    const Status custom_status =
        summary.custom_versions.write(writer, summary.versions.legacy_file_version);
    if (!custom_status) {
        return custom_status;
    }

    if (!saved_hash_gate) {
        writer.write_i32(summary.total_header_size);
    }

    const VersionView versions(summary.versions, summary.custom_versions);
    Status status = writer.write_fstring(summary.package_name);
    if (!status) {
        return status;
    }
    writer.write_u32(summary.effective_package_flags());

    writer.write_i32(summary.name_count);
    writer.write_i32(summary.name_offset);
    if (versions.ue5_at_least(ue5_version::kAddSoftObjectPathList)) {
        writer.write_i32(summary.soft_object_paths_count);
        writer.write_i32(summary.soft_object_paths_offset);
    }
    if (!summary.is_filter_editor_only() &&
        versions.ue4_at_least(ue4_version::kLocalizationId)) {
        status = writer.write_fstring(summary.localization_id);
        if (!status) {
            return status;
        }
    }
    if (versions.ue4_at_least(ue4_version::kSerializeTextInPackages)) {
        writer.write_i32(summary.gatherable_text_data_count);
        writer.write_i32(summary.gatherable_text_data_offset);
    }
    writer.write_i32(summary.export_count);
    writer.write_i32(summary.export_offset);
    writer.write_i32(summary.import_count);
    writer.write_i32(summary.import_offset);
    if (versions.ue5_at_least(ue5_version::kVerseCells)) {
        writer.write_i32(summary.cell_export_count);
        writer.write_i32(summary.cell_export_offset);
        writer.write_i32(summary.cell_import_count);
        writer.write_i32(summary.cell_import_offset);
    }
    if (versions.ue5_at_least(ue5_version::kMetadataSerializationOffset)) {
        writer.write_i32(summary.metadata_offset);
    }
    writer.write_i32(summary.depends_offset);
    if (versions.ue4_at_least(ue4_version::kSoftPackageReferences)) {
        writer.write_i32(summary.soft_package_references_count);
        writer.write_i32(summary.soft_package_references_offset);
    }
    if (versions.ue4_at_least(ue4_version::kSearchableNames)) {
        writer.write_i32(summary.searchable_names_offset);
    }
    writer.write_i32(summary.thumbnail_table_offset);
    if (versions.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        writer.write_i32(summary.import_type_hierarchies_count);
        writer.write_i32(summary.import_type_hierarchies_offset);
    }
    if (!saved_hash_gate) {
        writer.write_guid(summary.legacy_guid);
    }
    if (!summary.is_filter_editor_only() &&
        versions.ue4_at_least(ue4_version::kPackageOwner)) {
        writer.write_guid(summary.persistent_guid);
        if (versions.ue4 < ue4_version::kNonOuterPackageImport) {
            writer.write_guid(summary.owner_persistent_guid);
        }
    }

    if (summary.generations.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Too many generation records"));
    }
    writer.write_i32(static_cast<std::int32_t>(summary.generations.size()));
    for (const GenerationInfo& generation : summary.generations) {
        writer.write_i32(generation.export_count);
        writer.write_i32(generation.name_count);
    }

    if (versions.ue4_at_least(ue4_version::kEngineVersionObject)) {
        writer.write_engine_version(summary.saved_by_engine_version);
        if (versions.ue4_at_least(ue4_version::kCompatibleEngineVersion)) {
            writer.write_engine_version(summary.compatible_with_engine_version);
        }
    } else {
        writer.write_i32(summary.engine_changelist);
    }

    writer.write_u32(summary.compression_flags);
    writer.write_i32(0);
    writer.write_u32(summary.package_source);

    if (summary.additional_packages_to_cook.size() >
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Too many AdditionalPackagesToCook entries"));
    }
    writer.write_i32(static_cast<std::int32_t>(summary.additional_packages_to_cook.size()));
    for (const FString& entry : summary.additional_packages_to_cook) {
        status = writer.write_fstring(entry);
        if (!status) {
            return status;
        }
    }

    if (summary.versions.legacy_file_version > -7) {
        writer.write_i32(summary.num_texture_allocations);
    }

    writer.write_i32(summary.asset_registry_data_offset);
    writer.write_i64(summary.bulk_data_start_offset);
    if (versions.ue4_at_least(ue4_version::kWorldLevelInfo)) {
        writer.write_i32(summary.world_tile_info_data_offset);
    }
    if (versions.ue4_at_least(ue4_version::kChunkIdsArray)) {
        if (summary.chunk_ids.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Too many ChunkIDs"));
        }
        writer.write_i32(static_cast<std::int32_t>(summary.chunk_ids.size()));
        for (std::int32_t chunk_id : summary.chunk_ids) {
            writer.write_i32(chunk_id);
        }
    } else if (versions.ue4_at_least(ue4_version::kAddedChunkId)) {
        writer.write_i32(summary.has_legacy_chunk_id ? summary.legacy_chunk_id : 0);
    }

    if (versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
        writer.write_i32(summary.preload_dependency_count);
        writer.write_i32(summary.preload_dependency_offset);
    }
    if (versions.ue5_at_least(ue5_version::kNamesReferencedFromExportData)) {
        writer.write_i32(summary.names_referenced_from_export_data_count);
    }
    if (versions.ue5_at_least(ue5_version::kPayloadToc)) {
        writer.write_i64(summary.payload_toc_offset);
    }
    if (versions.ue5_at_least(ue5_version::kDataResources)) {
        writer.write_i32(summary.data_resource_offset);
    }
    return {};
}

Status validate_package_summary(const PackageSummary& summary, std::uint64_t file_size,
                                const ParseLimits& limits, Diagnostics& diagnostics) {
    (void)limits;
    if (summary.summary_end_offset > file_size) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "Summary extends beyond file size", "summary"));
    }
    if (summary.total_header_size < 0 ||
        static_cast<std::uint64_t>(summary.total_header_size) > file_size) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "TotalHeaderSize " + std::to_string(summary.total_header_size) +
                " is outside file size",
            "summary"));
    }
    if (summary.summary_end_offset > static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Summary end offset exceeds TotalHeaderSize", "summary"));
    }
    if (summary.name_count < 0 || summary.export_count < 0 || summary.import_count < 0 ||
        summary.soft_object_paths_count < 0 || summary.gatherable_text_data_count < 0 ||
        summary.soft_package_references_count < 0 || summary.import_type_hierarchies_count < 0 ||
        summary.cell_export_count < 0 || summary.cell_import_count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary contains a negative table count", "summary"));
    }
    if (summary.names_referenced_from_export_data_count < 0 ||
        summary.names_referenced_from_export_data_count > summary.name_count) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "NamesReferencedFromExportDataCount is outside [0, NameCount]", "summary"));
    }
    if (summary.preload_dependency_count < -1) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "PreloadDependencyCount is below the -1 sentinel", "summary"));
    }
    if (summary.bulk_data_start_offset < 0 ||
        static_cast<std::uint64_t>(summary.bulk_data_start_offset) > file_size) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "BulkDataStartOffset is outside file bounds",
            "summary"));
    }
    Status status = validate_non_negative_offset(summary.name_offset, "NameOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.soft_object_paths_offset,
                                          "SoftObjectPathsOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.gatherable_text_data_offset,
                                          "GatherableTextDataOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.export_offset, "ExportOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.import_offset, "ImportOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.cell_export_offset, "CellExportOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.cell_import_offset, "CellImportOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.metadata_offset, "MetaDataOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.depends_offset, "DependsOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.soft_package_references_offset,
                                          "SoftPackageReferencesOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.searchable_names_offset,
                                          "SearchableNamesOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.thumbnail_table_offset,
                                          "ThumbnailTableOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.import_type_hierarchies_offset,
                                          "ImportTypeHierarchiesOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.asset_registry_data_offset,
                                          "AssetRegistryDataOffset");
    if (!status) {
        return status;
    }
    status = validate_non_negative_offset(summary.world_tile_info_data_offset,
                                          "WorldTileInfoDataOffset");
    if (!status) {
        return status;
    }
    if (summary.preload_dependency_count >= 1) {
        status = validate_non_negative_offset(summary.preload_dependency_offset,
                                              "PreloadDependencyOffset");
        if (!status) {
            return status;
        }
    }
    if (summary.payload_toc_offset > 0 &&
        static_cast<std::uint64_t>(summary.payload_toc_offset) > file_size) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "PayloadTocOffset is beyond end of file",
            "summary"));
    }
    if (summary.has_saved_hash && summary.saved_hash_offset + 20U >
                                      static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SavedHash field lies outside header", "summary"));
    }
    if (summary.cell_export_count != 0 || summary.cell_import_count != 0) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Non-empty Verse cell import/export tables are present; their payload layout is not "
            "specified by the supplied specification",
            "summary"));
    }
    (void)diagnostics;
    return {};
}

} // namespace libuasset
