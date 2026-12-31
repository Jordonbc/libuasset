// SPDX-License-Identifier: MPL-2.0

#include "package/package_summary.h"

#include "format/serialization_archive.h"
#include "package/package_summary_fields.h"

namespace libuasset {

/**
 * Returns true when a PKG_FilterEditorOnly summary still carries its normally
 * gated localization and GUID fields, distinguishing a level-flag-only edit
 * from a genuinely filtered summary layout so bounds validation can run before
 * the forbidden flag is classified.
 */
ValueResult<bool> summary_filter_fields_present_after_flags(const PackageSummary& summary,
                                                            BinaryReader& reader,
                                                            const ParseLimits& limits,
                                                            bool strict_boundaries);

namespace {

using namespace summary_fields;

/** Number of 32-bit words in a Guid. */
constexpr std::size_t GGuidWordCount = 4U;
/** Size of one Guid word in bytes. */
constexpr std::size_t GGuidWordSizeBytes = 4U;
/** Bits per byte. */
constexpr unsigned GBitsPerByte = 8U;
/** Shift for the second byte in a little-endian word. */
constexpr unsigned GByteShift1 = GBitsPerByte;
/** Shift for the third byte in a little-endian word. */
constexpr unsigned GByteShift2 = GBitsPerByte * 2U;
/** Shift for the fourth byte in a little-endian word. */
constexpr unsigned GByteShift3 = GBitsPerByte * 3U;
/** Mask extracting one byte from a wider value. */
constexpr std::uint32_t GByteMask = 0xFFU;
/** Offset of the legacy file version field in the summary. */
constexpr std::uint64_t GLegacyVersionFieldOffset = 4U;
/** Offset of the UE4 version field in the summary. */
constexpr std::uint64_t GUE4VersionFieldOffset = 12U;
/** Offset of the UE5 version field in the summary. */
constexpr std::uint64_t GUE5VersionFieldOffset = 16U;
/** Offset of the licensee version field in the summary. */
constexpr std::uint64_t GLicenseeVersionFieldOffset = 20U;
/** Number of hexadecimal digits used to format a uint32. */
constexpr int GHexU32DigitCount = 8;
/** Number of bits per hexadecimal digit. */
constexpr unsigned GHexNibbleBits = 4U;
/** Mask extracting one hexadecimal digit. */
constexpr std::uint32_t GHexNibbleMask = 0xFU;

/** Builds a summary diagnostic with structured path/limit fields. */
Error make_summary_error(ErrorCategory category, std::string message, std::uint64_t offset,
                         std::string path, std::string limit) {
    Error error = make_error(category, std::move(message), "summary", offset);
    error.path = std::move(path);
    error.limit = std::move(limit);
    return error;
}

/**
 * Formats an unsigned 32-bit value as eight lowercase hexadecimal digits.
 *
 * @param value Value to format.
 * @return Lowercase hexadecimal string without a prefix.
 */
std::string hex_u32(std::uint32_t value) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out(static_cast<std::size_t>(GHexU32DigitCount), '0');
    for (int index = GHexU32DigitCount - 1; index >= 0; --index) {
        out[static_cast<std::size_t>(GHexU32DigitCount - 1 - index)] =
            kDigits[(value >> (static_cast<unsigned>(index) * GHexNibbleBits)) & GHexNibbleMask];
    }
    return out;
}

/** Narrows a summary reader to TotalHeaderSize once the field is known. */
Status narrow_summary_reader(BinaryReader& reader, std::int32_t total_header_size,
                             bool strict_total_header_size) {
    const std::uint64_t header_size =
        total_header_size > 0 ? static_cast<std::uint64_t>(total_header_size) : 0U;
    if (header_size < reader.position()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary end offset exceeds TotalHeaderSize", "summary"));
    }
    if (header_size > reader.size()) {
        if (strict_total_header_size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "TotalHeaderSize is outside file size", "summary"));
        }
        return {};
    }
    ValueResult<BinaryReader> bounded = reader.reader_at(0U, header_size);
    if (!bounded) {
        return std::unexpected(bounded.error());
    }
    const Status seek_status = bounded->seek(reader.position());
    if (!seek_status) {
        return seek_status;
    }
    reader = std::move(*bounded);
    return {};
}

/** Narrows a summary reader to a known section start at or above its cursor. */
Status narrow_summary_to_offset(BinaryReader& reader, std::uint64_t section_offset) {
    if (section_offset < reader.position() || section_offset > reader.size()) {
        return {};
    }
    ValueResult<BinaryReader> narrowed = reader.reader_at(0U, section_offset);
    if (!narrowed) {
        return std::unexpected(narrowed.error());
    }
    const Status seek_status = narrowed->seek(reader.position());
    if (!seek_status) {
        return seek_status;
    }
    reader = std::move(*narrowed);
    return {};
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
    summary.preload_dependency_count = GAbsentOffsetSentinel;
    summary.payload_toc_offset = GAbsentOffsetSentinel;
    summary.data_resource_offset = GAbsentOffsetSentinel;
    summary.name_count = 0;
    summary.export_count = 0;
    summary.import_count = 0;
    summary.generation_count = 0;
    summary.names_referenced_from_export_data_count = 0;
    return summary;
}

ValueResult<PackageSummary> read_package_summary(BinaryReader& caller_reader,
                                                 const ParseLimits& limits,
                                                 const SummaryReadOptions& options) {
    BinaryReader reader = caller_reader;
    const std::uint64_t input_file_size = reader.size();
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
            GLegacyVersionFieldOffset, "summary.LegacyFileVersion", "supported=-9..-1"));
    }
    if (summary.versions.legacy_file_version < kOldestSupportedLegacyFileVersion) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "LegacyFileVersion " + std::to_string(summary.versions.legacy_file_version) +
                " is newer than supported format generation -9",
            GLegacyVersionFieldOffset, "summary.LegacyFileVersion", "supported=-9..-1"));
    }

    {
        LoadArchive archive(reader, SerializationContext(summary.versions, limits, nullptr));
        status = summary_fields::global_versions(archive, summary);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    // Early-exit version contract from Specifications/03-Package-Summary.md
    // section 2 and Specifications/04-Versioning.md section 7.
    if (summary.versions.is_unversioned_native()) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_unversioned,
            "All stored global versions are zero (unversioned-native package): FileVersionUE4=0, "
            "FileVersionUE5=0, FileVersionLicenseeUE=0; unsupported",
            GUE4VersionFieldOffset, "summary.global_versions", "nonzero-global-version-required"));
    }
    if (summary.versions.ue4 < ue4_version::kOldestLoadable) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE4 " + std::to_string(summary.versions.ue4) +
                " is below oldest loadable version " + std::to_string(ue4_version::kOldestLoadable),
            GUE4VersionFieldOffset, "summary.FileVersionUE4",
            "minimum=" + std::to_string(ue4_version::kOldestLoadable)));
    }
    if (summary.versions.ue4 > kMaxSupportedUE4Version) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE4 " + std::to_string(summary.versions.ue4) + " is newer than supported " +
                std::to_string(kMaxSupportedUE4Version),
            GUE4VersionFieldOffset, "summary.FileVersionUE4",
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
            GUE5VersionFieldOffset, "summary.FileVersionUE5",
            "range=" + std::to_string(kFirstUE5Version) + ".." +
                std::to_string(kMaxSupportedUE5Version)));
    }
    if (summary.versions.licensee > kMaxSupportedLicenseeVersion) {
        return std::unexpected(make_summary_error(
            ErrorCategory::unsupported_version,
            "FileVersionLicenseeUE " + std::to_string(summary.versions.licensee) +
                " is newer than supported stock version " +
                std::to_string(kMaxSupportedLicenseeVersion),
            GLicenseeVersionFieldOffset, "summary.FileVersionLicenseeUE",
            "maximum=" + std::to_string(kMaxSupportedLicenseeVersion)));
    }

    const bool saved_hash_gate = summary.versions.ue5 >= GSavedHashGate;
    summary.has_saved_hash = saved_hash_gate;
    {
        LoadArchive archive(reader, SerializationContext(summary.versions, limits, nullptr));
        status = summary_fields::saved_hash_digest(archive, summary, &summary.saved_hash_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (saved_hash_gate) {
            status = summary_fields::total_header_size(archive, summary);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    }
    if (saved_hash_gate) {
        status = narrow_summary_reader(reader, summary.total_header_size,
                                       options.strict_total_header_size);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    status = summary.custom_versions.read(reader, summary.versions.legacy_file_version, limits);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (!saved_hash_gate) {
        LoadArchive archive(reader, SerializationContext(summary.versions, limits, nullptr));
        status = summary_fields::total_header_size(archive, summary);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = narrow_summary_reader(reader, summary.total_header_size,
                                       options.strict_total_header_size);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    const VersionView versions(summary.versions, summary.custom_versions);
    if (versions.ue5_at_least(ue5_version::kPackageSavedHash) != saved_hash_gate) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "SavedHash gate inconsistency", "summary"));
    }

    LoadArchive archive(reader, SerializationContext(versions, limits, nullptr));
    status = summary_fields::header_prefix(archive, summary, &summary.parsed_field_offsets);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (summary.name_count > 0 && summary.name_offset > 0) {
        status = narrow_summary_to_offset(reader,
                                          static_cast<std::uint64_t>(summary.name_offset));
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (summary.soft_object_paths_count > 0 && summary.soft_object_paths_offset > 0) {
        status = narrow_summary_to_offset(
            reader, static_cast<std::uint64_t>(summary.soft_object_paths_offset));
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    LoadArchive bounded_archive(reader, SerializationContext(versions, limits, nullptr));

    // Filtered-layout probe runs at the original point: after PackageFlags,
    // NameCount/NameOffset and SoftObjectPaths, before LocalizationId.
    bool omit_filtered_fields = summary.is_filter_editor_only();
    if (omit_filtered_fields && versions.ue4_at_least(ue4_version::kLocalizationId)) {
        const ValueResult<bool> fields_present = summary_filter_fields_present_after_flags(
            summary, reader, limits, options.strict_total_header_size);
        if (!fields_present) {
            return std::unexpected(fields_present.error());
        }
        omit_filtered_fields = !*fields_present;
    }
    status = summary_fields::fields_after_filter_probe(bounded_archive, summary,
                                                       omit_filtered_fields,
                                                       &summary.parsed_field_offsets);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = summary_fields::guid_fields(bounded_archive, summary, omit_filtered_fields);
    if (!status) {
        return std::unexpected(status.error());
    }

    if (!saved_hash_gate) {
        summary.saved_hash.fill(0);
        const std::uint32_t legacy_words[GGuidWordCount] = {
            summary.legacy_guid.a, summary.legacy_guid.b, summary.legacy_guid.c,
            summary.legacy_guid.d};
        for (std::size_t word = 0U; word < GGuidWordCount; ++word) {
            for (std::size_t byte = 0U; byte < GGuidWordSizeBytes; ++byte) {
                summary.saved_hash[word * GGuidWordSizeBytes + byte] = static_cast<std::uint8_t>(
                    (legacy_words[word] >> (byte * GBitsPerByte)) & GByteMask);
            }
        }
    }
    if (!summary.has_persistent_guid) {
        summary.persistent_guid.a =
            static_cast<std::uint32_t>(summary.saved_hash[0]) |
            (static_cast<std::uint32_t>(summary.saved_hash[1]) << GByteShift1) |
            (static_cast<std::uint32_t>(summary.saved_hash[2]) << GByteShift2) |
            (static_cast<std::uint32_t>(summary.saved_hash[3]) << GByteShift3);
        summary.persistent_guid.b =
            static_cast<std::uint32_t>(summary.saved_hash[4]) |
            (static_cast<std::uint32_t>(summary.saved_hash[5]) << GByteShift1) |
            (static_cast<std::uint32_t>(summary.saved_hash[6]) << GByteShift2) |
            (static_cast<std::uint32_t>(summary.saved_hash[7]) << GByteShift3);
        summary.persistent_guid.c =
            static_cast<std::uint32_t>(summary.saved_hash[8]) |
            (static_cast<std::uint32_t>(summary.saved_hash[9]) << GByteShift1) |
            (static_cast<std::uint32_t>(summary.saved_hash[10]) << GByteShift2) |
            (static_cast<std::uint32_t>(summary.saved_hash[11]) << GByteShift3);
        summary.persistent_guid.d =
            static_cast<std::uint32_t>(summary.saved_hash[12]) |
            (static_cast<std::uint32_t>(summary.saved_hash[13]) << GByteShift1) |
            (static_cast<std::uint32_t>(summary.saved_hash[14]) << GByteShift2) |
            (static_cast<std::uint32_t>(summary.saved_hash[15]) << GByteShift3);
    }

    status = summary_fields::generations_block(bounded_archive, summary);
    if (!status) {
        return std::unexpected(status.error());
    }

    status = summary_fields::engine_versions_block(bounded_archive, summary);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (summary.has_raw_saved_by_engine_version) {
        apply_historical_engine_version_correction(summary.saved_by_engine_version,
                                                   summary.versions.ue4);
    }
    if (summary.has_raw_compatible_with_engine_version) {
        apply_historical_engine_version_correction(summary.compatible_with_engine_version,
                                                   summary.versions.ue4);
    } else if (summary.has_compatible_with_engine_version &&
               !versions.ue4_at_least(ue4_version::kCompatibleEngineVersion)) {
        summary.compatible_with_engine_version = summary.saved_by_engine_version;
    }

    const bool has_forbidden_flags = (summary.package_flags & package_flags::kForbiddenMask) != 0U;
    const std::uint64_t compression_flags_offset = bounded_archive.position();
    summary.parsed_field_offsets.compression_flags = compression_flags_offset;
    status = summary_fields::compression_flags(bounded_archive, summary);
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
    status = summary_fields::compression_chunks_block(
        bounded_archive, summary, &summary.parsed_field_offsets.compressed_chunks);
    if (!status) {
        return std::unexpected(status.error());
    }

    status = summary_fields::package_source_block(bounded_archive, summary);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = summary_fields::cook_packages_block(bounded_archive, summary);
    if (!status) {
        return std::unexpected(status.error());
    }

    status = summary_fields::tail_fields_block(bounded_archive, summary,
                                               &summary.parsed_field_offsets.data_resource);
    if (!status) {
        return std::unexpected(status.error());
    }
    summary.summary_end_offset = bounded_archive.position();

    if (summary.total_header_size <= 0 ||
        static_cast<std::uint64_t>(summary.total_header_size) > input_file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TotalHeaderSize is outside file size", "summary"));
    }

    // Real UE5 editor packages use both -1 and 0 for an absent data-resource
    // table; 0 cannot locate a table because it is the package summary offset.
    // Positive offsets remain rejected as cooked-only data resources. Sentinel
    // and cooked-only classification is deferred to validate_package_summary
    // after summary bounds and forbidden-flag checks.
    caller_reader.set_byte_swapped(bounded_archive.reader().byte_swapped());
    const Status sync_status = caller_reader.seek(bounded_archive.position());
    if (!sync_status) {
        return std::unexpected(sync_status.error());
    }
    return summary;
}

} // namespace libuasset
