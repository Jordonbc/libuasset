#include "package_summary.h"

#include <limits>

#include "blake3.h"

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

void apply_historical_engine_version_correction(EngineVersion& version, std::int32_t ue4_version) {
    if (ue4_version < ue4_version::kCorrectLicenseeFlag && version.major == 4 &&
        version.minor == 26 && version.patch == 0 &&
        (version.changelist & 0x80000000U) != 0U &&
        (version.changelist & 0x7FFFFFFFU) >= 12740027U) {
        version.changelist &= 0x7FFFFFFFU;
    }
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
        if (versions.ue4() < ue4_version::kNonOuterPackageImport) {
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
        apply_historical_engine_version_correction(summary.saved_by_engine_version,
                                                   summary.versions.ue4);
        if (versions.ue4_at_least(ue4_version::kCompatibleEngineVersion)) {
            ValueResult<EngineVersion> compatible = reader.read_engine_version(limits);
            if (!compatible) {
                return std::unexpected(compatible.error());
            }
            summary.has_compatible_with_engine_version = true;
            summary.compatible_with_engine_version = std::move(*compatible);
            apply_historical_engine_version_correction(
                summary.compatible_with_engine_version, summary.versions.ue4);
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

} // namespace libuasset
