// SPDX-License-Identifier: MPL-2.0

#include "package/package_summary.h"

#include <limits>

#include "core/blake3.h"
#include "package/package_util.h"

namespace libuasset {

/**
 * Returns true when a PKG_FilterEditorOnly summary still carries its normally
 * gated localization and GUID fields, distinguishing a level-flag-only edit
 * from a genuinely filtered summary layout so bounds validation can run before
 * the forbidden flag is classified.
 */
bool summary_filter_fields_present_after_flags(const PackageSummary& summary, BinaryReader& reader,
                                               const ParseLimits& limits);

namespace {

/** Serialized size of a 32-bit field in bytes. */
constexpr std::uint64_t kInt32SizeBytes = 4U;
/** Minimum serialized size of an FString (length prefix) in bytes. */
constexpr std::uint64_t kFStringMinimumSizeBytes = 4U;
/** Serialized size of a legacy CompressedChunk (four 32-bit fields) in bytes. */
constexpr std::uint64_t kCompressedChunkSizeBytes = 16U;
/** Serialized size of one generation record (two 32-bit fields) in bytes. */
constexpr std::uint64_t kGenerationRecordSizeBytes = 8U;
/** Size of the SavedHash digest in bytes. */
constexpr std::size_t kSavedHashSize = 20U;
/** Number of 32-bit words in a Guid. */
constexpr std::size_t kGuidWordCount = 4U;
/** Size of one Guid word in bytes. */
constexpr std::size_t kGuidWordSizeBytes = 4U;
/** Bits per byte. */
constexpr unsigned kBitsPerByte = 8U;
/** Shift for the second byte in a little-endian word. */
constexpr unsigned kByteShift1 = kBitsPerByte;
/** Shift for the third byte in a little-endian word. */
constexpr unsigned kByteShift2 = kBitsPerByte * 2U;
/** Shift for the fourth byte in a little-endian word. */
constexpr unsigned kByteShift3 = kBitsPerByte * 3U;
/** Mask extracting one byte from a wider value. */
constexpr std::uint32_t kByteMask = 0xFFU;
/** Offset of the legacy file version field in the summary. */
constexpr std::uint64_t kLegacyVersionFieldOffset = 4U;
/** Offset of the UE4 version field in the summary. */
constexpr std::uint64_t kUE4VersionFieldOffset = 12U;
/** Offset of the UE5 version field in the summary. */
constexpr std::uint64_t kUE5VersionFieldOffset = 16U;
/** Offset of the licensee version field in the summary. */
constexpr std::uint64_t kLicenseeVersionFieldOffset = 20U;
/** Sentinel stored for absent offsets and counts in the summary. */
constexpr std::int32_t kAbsentOffsetSentinel = -1;
/** Legacy file version value whose summary omits the UE3 version field. */
constexpr std::int32_t kLegacyVersionWithoutUE3Field = -4;
/** Legacy file version at or below which the UE5 version field is present. */
constexpr std::int32_t kFirstLegacyVersionWithUE5Field = -8;
/** Legacy file version above which texture allocations are serialized. */
constexpr std::int32_t kLegacyVersionWithTextureAllocations = -7;
/** Historical engine major version affected by the licensee correction. */
constexpr std::int32_t kHistoricalCorrectionMajor = 4;
/** Historical engine minor version affected by the licensee correction. */
constexpr std::int32_t kHistoricalCorrectionMinor = 26;
/** High bit marking the licensee flag in the historical changelist. */
constexpr std::uint32_t kLicenseeFlagHighBit = 0x80000000U;
/** Mask clearing the licensee flag from the historical changelist. */
constexpr std::uint32_t kLicenseeChangelistMask = 0x7FFFFFFFU;
/** Minimum changelist affected by the historical licensee correction. */
constexpr std::uint32_t kHistoricalCorrectionMinChangelist = 12740027U;
/** Number of hexadecimal digits used to format a uint32. */
constexpr int kHexU32DigitCount = 8;
/** Number of bits per hexadecimal digit. */
constexpr unsigned kHexNibbleBits = 4U;
/** Mask extracting one hexadecimal digit. */
constexpr std::uint32_t kHexNibbleMask = 0xFU;

/** Builds a summary diagnostic with structured path/limit fields. */
Error make_summary_error(ErrorCategory category, std::string message, std::uint64_t offset,
                         std::string path, std::string limit) {
    Error error = make_error(category, std::move(message), "summary", offset);
    error.path = std::move(path);
    error.limit = std::move(limit);
    return error;
}

/**
 * Reads a bounded array count and verifies its minimum byte span fits.
 *
 * @param reader Reader positioned at the count field.
 * @param count Receives the parsed signed count.
 * @param element_size Minimum serialized bytes per element, or zero to skip span check.
 * @param limits Parsing limits bound the maximum entry count.
 * @param section Section name used in diagnostics.
 * @return Empty Status on success, or malformed_structure Error.
 */
Status read_array_count(BinaryReader& reader, std::int32_t& count, std::uint64_t element_size,
                        const ParseLimits& limits, std::string_view section) {
    std::int32_t decoded = 0;
    const Status status = reader.read_i32(decoded);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (decoded < 0) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "Negative array count in " + std::string(section),
            std::string(section), reader.position() - kInt32SizeBytes));
    }
    if (static_cast<std::uint64_t>(decoded) > limits.max_section_entries) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Array count exceeds configured limit in " + std::string(section),
                       std::string(section), reader.position() - kInt32SizeBytes));
    }
    if (element_size > 0) {
        const std::uint64_t count_u = static_cast<std::uint64_t>(decoded);
        if (count_u > reader.remaining() / element_size) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Array elements exceed remaining input in " + std::string(section),
                           std::string(section), reader.position()));
        }
    }
    count = decoded;
    return {};
}

/**
 * Applies the historical 4.26 licensee-bit correction to interpreted versions.
 *
 * @param version Engine version to normalize in place.
 * @param ue4_version Package FileVersionUE4 controlling the correction gate.
 */
void apply_historical_engine_version_correction(EngineVersion& version, std::int32_t ue4_version) {
    if (ue4_version < ue4_version::kCorrectLicenseeFlag &&
        version.major == kHistoricalCorrectionMajor &&
        version.minor == kHistoricalCorrectionMinor && version.patch == 0 &&
        (version.changelist & kLicenseeFlagHighBit) != 0U &&
        (version.changelist & kLicenseeChangelistMask) >= kHistoricalCorrectionMinChangelist) {
        version.changelist &= kLicenseeChangelistMask;
    }
}

/**
 * Formats an unsigned 32-bit value as eight lowercase hexadecimal digits.
 *
 * @param value Value to format.
 * @return Lowercase hexadecimal string without a prefix.
 */
std::string hex_u32(std::uint32_t value) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out(static_cast<std::size_t>(kHexU32DigitCount), '0');
    for (int index = kHexU32DigitCount - 1; index >= 0; --index) {
        out[static_cast<std::size_t>(kHexU32DigitCount - 1 - index)] =
            kDigits[(value >> (static_cast<unsigned>(index) * kHexNibbleBits)) & kHexNibbleMask];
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
    summary.preload_dependency_count = kAbsentOffsetSentinel;
    summary.payload_toc_offset = kAbsentOffsetSentinel;
    summary.data_resource_offset = kAbsentOffsetSentinel;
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
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_container,
            "Invalid package magic leading value 0x" + hex_u32(raw_tag) +
                "; expected 0x9E2A83C1 or swapped 0xC1832A9E" +
                (options.source_name.empty() ? std::string() : " (" + options.source_name + ")"),
            0, "summary.tag", "0x9E2A83C1|0xC1832A9E"));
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
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "LegacyFileVersion " + std::to_string(summary.versions.legacy_file_version) +
                " is a legacy pre-UE4 package format and is unsupported",
            kLegacyVersionFieldOffset, "summary.LegacyFileVersion", "supported=-9..-1"));
    }
    if (summary.versions.legacy_file_version < kOldestSupportedLegacyFileVersion) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "LegacyFileVersion " + std::to_string(summary.versions.legacy_file_version) +
                " is newer than supported format generation -9",
            kLegacyVersionFieldOffset, "summary.LegacyFileVersion", "supported=-9..-1"));
    }

    summary.versions.legacy_ue3_field_present =
        summary.versions.legacy_file_version != kLegacyVersionWithoutUE3Field;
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
    summary.versions.ue5_field_present =
        summary.versions.legacy_file_version <= kFirstLegacyVersionWithUE5Field;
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
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_unversioned,
            "All stored global versions are zero (unversioned-native package): FileVersionUE4=0, "
            "FileVersionUE5=0, FileVersionLicenseeUE=0; unsupported",
            kUE4VersionFieldOffset, "summary.global_versions", "nonzero-global-version-required"));
    }
    if (summary.versions.ue4 < ue4_version::kOldestLoadable) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE4 " + std::to_string(summary.versions.ue4) +
                " is below oldest loadable version " + std::to_string(ue4_version::kOldestLoadable),
            kUE4VersionFieldOffset, "summary.FileVersionUE4",
            "minimum=" + std::to_string(ue4_version::kOldestLoadable)));
    }
    if (summary.versions.ue4 > kMaxSupportedUE4Version) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE4 " + std::to_string(summary.versions.ue4) + " is newer than supported " +
                std::to_string(kMaxSupportedUE4Version),
            kUE4VersionFieldOffset, "summary.FileVersionUE4",
            "maximum=" + std::to_string(kMaxSupportedUE4Version)));
    }
    if (summary.versions.ue5_field_present &&
        ((summary.versions.ue5 != 0 && summary.versions.ue5 < kFirstUE5Version) ||
         summary.versions.ue5 > kMaxSupportedUE5Version)) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE5 " + std::to_string(summary.versions.ue5) +
                " is outside supported range " + std::to_string(kFirstUE5Version) + ".." +
                std::to_string(kMaxSupportedUE5Version),
            kUE5VersionFieldOffset, "summary.FileVersionUE5",
            "range=" + std::to_string(kFirstUE5Version) + ".." +
                std::to_string(kMaxSupportedUE5Version)));
    }
    if (summary.versions.licensee > kMaxSupportedLicenseeVersion) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "FileVersionLicenseeUE " + std::to_string(summary.versions.licensee) +
                " is newer than supported stock version " +
                std::to_string(kMaxSupportedLicenseeVersion),
            kLicenseeVersionFieldOffset, "summary.FileVersionLicenseeUE",
            "maximum=" + std::to_string(kMaxSupportedLicenseeVersion)));
    }

    const bool saved_hash_gate = summary.versions.ue5 >= ue5_version::kPackageSavedHash;
    summary.has_saved_hash = saved_hash_gate;
    if (saved_hash_gate) {
        summary.saved_hash_offset = reader.position();
        const ValueResult<std::span<const std::uint8_t>> hash_bytes =
            reader.read_span(kSavedHashSize);
        if (!hash_bytes) {
            return std::unexpected(hash_bytes.error());
        }
        for (std::size_t index = 0; index < kSavedHashSize; ++index) {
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
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "SavedHash gate inconsistency", "summary"));
    }

    ValueResult<FString> package_name = reader.read_fstring(limits);
    if (!package_name) {
        return std::unexpected(package_name.error());
    }
    summary.package_name = std::move(*package_name);

    const std::uint64_t package_flags_offset = reader.position();
    status = reader.read_u32(summary.package_flags);
    if (!status) {
        return std::unexpected(status.error());
    }
    // Forbidden flag rejection is deferred to validate_package_summary so all
    // summary bounds checks run before the flag classification decision
    // (Specifications/27-Validation.md section 2 steps 5 and 6).
    (void)package_flags_offset;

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

    bool omit_filtered_fields = summary.is_filter_editor_only();
    if (omit_filtered_fields && versions.ue4_at_least(ue4_version::kLocalizationId)) {
        omit_filtered_fields = !summary_filter_fields_present_after_flags(summary, reader, limits);
    }
    if (!omit_filtered_fields && versions.ue4_at_least(ue4_version::kLocalizationId)) {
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
        const std::uint32_t legacy_words[kGuidWordCount] = {
            summary.legacy_guid.a, summary.legacy_guid.b, summary.legacy_guid.c,
            summary.legacy_guid.d};
        for (std::size_t word = 0; word < kGuidWordCount; ++word) {
            for (std::size_t byte = 0; byte < kGuidWordSizeBytes; ++byte) {
                summary.saved_hash[word * kGuidWordSizeBytes + byte] = static_cast<std::uint8_t>(
                    (legacy_words[word] >> (byte * kBitsPerByte)) & kByteMask);
            }
        }
    }

    if (!omit_filtered_fields && versions.ue4_at_least(ue4_version::kPackageOwner)) {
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
        summary.persistent_guid.a =
            static_cast<std::uint32_t>(summary.saved_hash[0]) |
            (static_cast<std::uint32_t>(summary.saved_hash[1]) << kByteShift1) |
            (static_cast<std::uint32_t>(summary.saved_hash[2]) << kByteShift2) |
            (static_cast<std::uint32_t>(summary.saved_hash[3]) << kByteShift3);
        summary.persistent_guid.b =
            static_cast<std::uint32_t>(summary.saved_hash[4]) |
            (static_cast<std::uint32_t>(summary.saved_hash[5]) << kByteShift1) |
            (static_cast<std::uint32_t>(summary.saved_hash[6]) << kByteShift2) |
            (static_cast<std::uint32_t>(summary.saved_hash[7]) << kByteShift3);
        summary.persistent_guid.c =
            static_cast<std::uint32_t>(summary.saved_hash[8]) |
            (static_cast<std::uint32_t>(summary.saved_hash[9]) << kByteShift1) |
            (static_cast<std::uint32_t>(summary.saved_hash[10]) << kByteShift2) |
            (static_cast<std::uint32_t>(summary.saved_hash[11]) << kByteShift3);
        summary.persistent_guid.d =
            static_cast<std::uint32_t>(summary.saved_hash[12]) |
            (static_cast<std::uint32_t>(summary.saved_hash[13]) << kByteShift1) |
            (static_cast<std::uint32_t>(summary.saved_hash[14]) << kByteShift2) |
            (static_cast<std::uint32_t>(summary.saved_hash[15]) << kByteShift3);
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
        static_cast<std::uint64_t>(summary.generation_count) >
            reader.remaining() / kGenerationRecordSizeBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Generation records exceed remaining input", "summary"));
    }
    summary.generations.resize(static_cast<std::size_t>(summary.generation_count));
    for (std::int32_t generation_index = 0; generation_index < summary.generation_count;
         ++generation_index) {
        GenerationInfo& generation =
            summary.generations[static_cast<std::size_t>(generation_index)];
        const std::uint64_t generation_offset = reader.position();
        status = reader.read_i32(generation.export_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(generation.name_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (generation.export_count < 0 || generation.name_count < 0) {
            return std::unexpected(
                make_summary_error(ErrorCategory::malformed_structure,
                                   "Generations[" + std::to_string(generation_index) +
                                       "] contains a negative export or name count",
                                   generation_offset, "summary.Generations", "minimum=0"));
        }
    }

    if (versions.ue4_at_least(ue4_version::kEngineVersionObject)) {
        ValueResult<EngineVersion> saved = reader.read_engine_version(limits);
        if (!saved) {
            return std::unexpected(saved.error());
        }
        summary.has_saved_by_engine_version = true;
        summary.saved_by_engine_version = std::move(*saved);
        summary.has_raw_saved_by_engine_version = true;
        summary.raw_saved_by_engine_version = summary.saved_by_engine_version;
        apply_historical_engine_version_correction(summary.saved_by_engine_version,
                                                   summary.versions.ue4);
        if (versions.ue4_at_least(ue4_version::kCompatibleEngineVersion)) {
            ValueResult<EngineVersion> compatible = reader.read_engine_version(limits);
            if (!compatible) {
                return std::unexpected(compatible.error());
            }
            summary.has_compatible_with_engine_version = true;
            summary.compatible_with_engine_version = std::move(*compatible);
            summary.has_raw_compatible_with_engine_version = true;
            summary.raw_compatible_with_engine_version = summary.compatible_with_engine_version;
            apply_historical_engine_version_correction(summary.compatible_with_engine_version,
                                                       summary.versions.ue4);
        } else {
            summary.has_compatible_with_engine_version = true;
            summary.compatible_with_engine_version = summary.saved_by_engine_version;
            summary.has_raw_compatible_with_engine_version = false;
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

    const bool has_forbidden_flags = (summary.package_flags & package_flags::kForbiddenMask) != 0U;
    const std::uint64_t compression_flags_offset = reader.position();
    status = reader.read_u32(summary.compression_flags);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (summary.compression_flags != 0U && !has_forbidden_flags) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_compression,
            "Legacy package-level CompressionFlags is nonzero (0x" +
                hex_u32(summary.compression_flags) +
                "); supported packages use 0 and the specification does not enumerate valid "
                "compression masks",
            compression_flags_offset, "summary.CompressionFlags", "required=0"));
    }
    const std::uint64_t compressed_chunks_offset = reader.position();
    std::int32_t compressed_chunk_count = 0;
    status = read_array_count(reader, compressed_chunk_count, kCompressedChunkSizeBytes, limits,
                              "compressed-chunks");
    if (!status) {
        return std::unexpected(status.error());
    }
    if (compressed_chunk_count != 0 && !has_forbidden_flags) {
        return std::unexpected(
            make_summary_error(ErrorCategory::unsupported_compression,
                               "Non-empty legacy CompressedChunks array is unsupported (count " +
                                   std::to_string(compressed_chunk_count) + ")",
                               compressed_chunks_offset, "summary.CompressedChunks", "count=0"));
    }
    if (compressed_chunk_count != 0) {
        // A forbidden package flag is reported before compression after summary
        // bounds validation; consume the chunk records so later fields parse.
        summary.compressed_chunks.resize(static_cast<std::size_t>(compressed_chunk_count));
        for (CompressedChunk& chunk : summary.compressed_chunks) {
            status = reader.read_i32(chunk.uncompressed_offset);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = reader.read_i32(chunk.uncompressed_size);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = reader.read_i32(chunk.compressed_offset);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = reader.read_i32(chunk.compressed_size);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    }

    status = reader.read_u32(summary.package_source);
    if (!status) {
        return std::unexpected(status.error());
    }

    std::int32_t cook_count = 0;
    status = read_array_count(reader, cook_count, kFStringMinimumSizeBytes, limits,
                              "additional-packages-to-cook");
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

    if (summary.versions.legacy_file_version > kLegacyVersionWithTextureAllocations) {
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
        status = read_array_count(reader, chunk_count, kInt32SizeBytes, limits, "chunk-ids");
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
        summary.preload_dependency_count = kAbsentOffsetSentinel;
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
        summary.payload_toc_offset = kAbsentOffsetSentinel;
    }
    std::uint64_t data_resource_field_offset = 0U;
    if (versions.ue5_at_least(ue5_version::kDataResources)) {
        data_resource_field_offset = reader.position();
        status = reader.read_i32(summary.data_resource_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
    } else {
        summary.data_resource_offset = kAbsentOffsetSentinel;
    }

    (void)data_resource_field_offset;
    summary.summary_end_offset = reader.position();

    // Real UE5 editor packages use both -1 and 0 for an absent data-resource
    // table; 0 cannot locate a table because it is the package summary offset.
    // Positive offsets remain rejected as cooked-only data resources. Sentinel
    // and cooked-only classification is deferred to validate_package_summary
    // after summary bounds and forbidden-flag checks.
    return summary;
}

} // namespace libuasset
