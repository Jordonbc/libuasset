// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <concepts>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

#include "core/error.h"
#include "core/versioning.h"
#include "format/serialization_archive.h"
#include "package/package_summary.h"

namespace libuasset {

/**
 * Shared version-gated field blocks for the package summary header.
 *
 * Each block serializes one contiguous run of summary fields through a shared
 * archive using the same version gate on load and save, so the field layout and
 * gates have a single definition. Callers keep the genuinely asymmetric parts
 * around them: magic/endian detection and version rejection, SavedHash
 * verification, the filtered-layout probe, raw-vs-effective engine version
 * correction and diagnostics.
 *
 * The blocks are templated on the archive and summary types so one definition
 * serves both load and save archives and const save sources.
 */
namespace summary_fields {

/**
 * Concept restricting summary field blocks to PackageSummary (or cv-qualified
 * references to it) so one definition serves load and save directions.
 */
template <typename T>
concept PackageSummaryLike = std::same_as<std::remove_cvref_t<T>, PackageSummary>;

/**
 * Tightens a loading summary archive before a known active section start.
 *
 * Starts at or beyond the current cursor become the new reader ceiling so a
 * later summary field cannot consume section bytes.
 *
 * @param archive Loading summary archive to narrow.
 * @param active True when the locator denotes an active section.
 * @param section_offset Locator offset; non-positive or inactive values are ignored.
 * @return Empty Status on success, or an Error if narrowing/seek fails.
 */
template <SerializationArchive Archive>
Status tighten_summary_reader_bound(Archive& archive, bool active, std::int64_t section_offset)
    requires Archive::is_loading
{
    if (!active || section_offset <= 0) {
        return {};
    }
    const std::uint64_t bound = static_cast<std::uint64_t>(section_offset);
    BinaryReader& reader = archive.reader();
    if (bound < reader.position() || bound > reader.size()) {
        return {};
    }
    ValueResult<BinaryReader> narrowed = reader.reader_at(0U, bound);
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

/** Serialized size of a 32-bit summary field. */
inline constexpr std::uint64_t GInt32SizeBytes = 4U;
/** Serialized size of a Guid summary field. */
inline constexpr std::uint64_t GGuidSizeBytes = 16U;
/** Serialized size of the SavedHash digest in bytes. */
inline constexpr std::uint64_t GSavedHashSizeBytes = 20U;
/** Serialized size of one generation record (two 32-bit fields). */
inline constexpr std::uint64_t GGenerationRecordSizeBytes = 8U;
/** Serialized size of one legacy compressed chunk (four 32-bit fields). */
inline constexpr std::uint64_t GCompressedChunkSizeBytes = 16U;
/** Minimum serialized size of an FString (length prefix). */
inline constexpr std::uint64_t GFStringMinimumSizeBytes = 4U;
/** Sentinel stored for absent offsets and counts in the summary. */
inline constexpr std::int32_t GAbsentOffsetSentinel = -1;
/** Legacy file version value whose summary omits the UE3 version field. */
inline constexpr std::int32_t GLegacyWithoutUE3Field = -4;
/** Legacy file version at or below which the UE5 version field is present. */
inline constexpr std::int32_t GLegacyFirstWithUE5Field = -8;
/** Legacy file version above which texture allocations are serialized. */
inline constexpr std::int32_t GLegacyWithTextureAllocations = -7;
/** UE5 version at which the SavedHash field replaces the legacy GUID. */
inline constexpr std::int32_t GSavedHashGate = ue5_version::kPackageSavedHash;
/** Historical engine major version affected by the licensee correction. */
inline constexpr std::int32_t GHistoricalCorrectionMajor = 4;
/** Historical engine minor version affected by the licensee correction. */
inline constexpr std::int32_t GHistoricalCorrectionMinor = 26;
/** High bit marking the licensee flag in the historical changelist. */
inline constexpr std::uint32_t GLicenseeFlagHighBit = 0x80000000U;
/** Mask clearing the licensee flag from the historical changelist. */
inline constexpr std::uint32_t GLicenseeChangelistMask = 0x7FFFFFFFU;
/** Minimum changelist affected by the historical licensee correction. */
inline constexpr std::uint32_t GHistoricalCorrectionMinChangelist = 12740027U;

/**
 * Applies the historical 4.26 licensee-bit correction to an interpreted engine
 * version when the UE4 gate is active.
 */
inline void apply_historical_engine_version_correction(EngineVersion& version,
                                                       std::int32_t ue4_version) noexcept {
    if (ue4_version < ue4_version::kCorrectLicenseeFlag &&
        version.major == GHistoricalCorrectionMajor &&
        version.minor == GHistoricalCorrectionMinor && version.patch == 0 &&
        (version.changelist & GLicenseeFlagHighBit) != 0U &&
        (version.changelist & GLicenseeChangelistMask) >= GHistoricalCorrectionMinChangelist) {
        version.changelist &= GLicenseeChangelistMask;
    }
}

/**
 * Serializes the optional legacy UE3, UE4, UE5 and licensee global versions.
 *
 * On load the caller has already read and range-checked the raw legacy version
 * and stored it on the archive's file versions; the legacy flags are consumed
 * from there so load and save share the optional UE3/UE5 presence gates.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status global_versions(Archive& archive, Summary& summary) {
    const PackageFileVersion& versions = *archive.file_versions();
    if (versions.legacy_file_version != GLegacyWithoutUE3Field) {
        const Status status = archive.i32(summary.versions.legacy_ue3_version);
        if (!status) {
            return status;
        }
    }
    if constexpr (Archive::is_loading) {
        summary.versions.legacy_ue3_field_present =
            versions.legacy_file_version != GLegacyWithoutUE3Field;
        if (!summary.versions.legacy_ue3_field_present) {
            summary.versions.legacy_ue3_version = 0;
        }
    }
    {
        const Status status = archive.i32(summary.versions.ue4);
        if (!status) {
            return status;
        }
    }
    const bool has_ue5 = versions.legacy_file_version <= GLegacyFirstWithUE5Field;
    if (has_ue5) {
        const Status status = archive.i32(summary.versions.ue5);
        if (!status) {
            return status;
        }
    } else if constexpr (Archive::is_loading) {
        summary.versions.ue5 = 0;
    }
    if constexpr (Archive::is_loading) {
        summary.versions.ue5_field_present = has_ue5;
    }
    return archive.i32(summary.versions.licensee);
}

/**
 * Serializes the SavedHash digest and TotalHeaderSize prelude.
 *
 * Version ordering differs between load and save: SavedHash-era summaries
 * serialize the digest and TotalHeaderSize before the custom-version container,
 * legacy summaries serialize TotalHeaderSize after it. This block handles the
 * pre-container SavedHash digest (capturing its offset and, on load, its bytes)
 * and records whether the SavedHash gate is active.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status saved_hash_digest(Archive& archive, Summary& summary,
                         std::uint64_t* saved_hash_offset = nullptr) {
    const bool has_saved_hash = archive.ue5_at_least(GSavedHashGate);
    if constexpr (Archive::is_loading) {
        summary.has_saved_hash = has_saved_hash;
    }
    if (!has_saved_hash) {
        return {};
    }
    if (saved_hash_offset != nullptr) {
        *saved_hash_offset = archive.position();
    }
    if constexpr (Archive::is_loading) {
        const Status hash_status = archive.reader().read_into(
            std::span<std::uint8_t>(summary.saved_hash.data(), GSavedHashSizeBytes));
        if (!hash_status) {
            return hash_status;
        }
    } else {
        return archive.bytes(
            std::span<const std::uint8_t>(summary.saved_hash.data(), summary.saved_hash.size()));
    }
    return {};
}

/** Serializes TotalHeaderSize at its current archive position. */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status total_header_size(Archive& archive, Summary& summary) {
    return archive.i32(summary.total_header_size);
}

/**
 * Serializes the summary header prefix through the optional soft-object-path
 * fields: package name, PackageFlags, name table count/offset and soft object
 * path count/offset.
 *
 * The original parser reads exactly this prefix before probing for a filtered
 * layout at the localization gate. Callers pass the position where the probe
 * occurs (after this block) and then call fields_after_filter_probe().
 *
 * @param archive Shared archive.
 * @param summary Summary receiving or supplying fields.
 * @param record_offsets Optional load-only sink for validation field offsets.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status header_prefix(Archive& archive, Summary& summary,
                     PackageSummary::ParsedFieldOffsets* record_offsets = nullptr) {
    {
        const Status name_status = archive.fstring(summary.package_name);
        if (!name_status) {
            return name_status;
        }
    }
    if constexpr (Archive::is_loading) {
        if (record_offsets != nullptr) {
            record_offsets->package_flags = archive.position();
        }
    }
    if constexpr (Archive::is_loading) {
        const Status flags_status = archive.u32(summary.package_flags);
        if (!flags_status) {
            return flags_status;
        }
    } else {
        // Transient package flags are masked out when serializing so the
        // written header stays canonical.
        const Status flags_status = archive.u32(summary.effective_package_flags());
        if (!flags_status) {
            return flags_status;
        }
    }
    const Status name_count_status = archive.i32(summary.name_count);
    if (!name_count_status) {
        return name_count_status;
    }
    const Status name_offset_status = archive.i32(summary.name_offset);
    if (!name_offset_status) {
        return name_offset_status;
    }
    if constexpr (Archive::is_loading) {
        const Status bound_status = tighten_summary_reader_bound(
            archive, summary.name_count > 0, summary.name_offset);
        if (!bound_status) {
            return bound_status;
        }
    }
    if (archive.ue5_at_least(ue5_version::kAddSoftObjectPathList)) {
        const Status count_status = archive.i32(summary.soft_object_paths_count);
        if (!count_status) {
            return count_status;
        }
        const Status offset_status = archive.i32(summary.soft_object_paths_offset);
        if (!offset_status) {
            return offset_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status = tighten_summary_reader_bound(
                archive, summary.soft_object_paths_count > 0,
                summary.soft_object_paths_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    }
    return {};
}

/**
 * Serializes the summary fields following the filtered-layout probe location
 * through ImportTypeHierarchies.
 *
 * @param archive Shared archive.
 * @param summary Summary receiving or supplying fields.
 * @param omit_filtered_fields True when filtered-layout fields are omitted.
 * @param record_offsets Optional load-only sink for validation field offsets.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status fields_after_filter_probe(Archive& archive, Summary& summary, bool omit_filtered_fields,
                                 PackageSummary::ParsedFieldOffsets* record_offsets = nullptr) {
    if (!omit_filtered_fields && archive.ue4_at_least(ue4_version::kLocalizationId)) {
        const Status localization_status = archive.fstring(summary.localization_id);
        if (!localization_status) {
            return localization_status;
        }
    }
    if (archive.ue4_at_least(ue4_version::kSerializeTextInPackages)) {
        const Status count_status = archive.i32(summary.gatherable_text_data_count);
        if (!count_status) {
            return count_status;
        }
        const Status offset_status = archive.i32(summary.gatherable_text_data_offset);
        if (!offset_status) {
            return offset_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status = tighten_summary_reader_bound(
                archive, summary.gatherable_text_data_count > 0,
                summary.gatherable_text_data_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    }
    const Status export_count_status = archive.i32(summary.export_count);
    if (!export_count_status) {
        return export_count_status;
    }
    const Status export_offset_status = archive.i32(summary.export_offset);
    if (!export_offset_status) {
        return export_offset_status;
    }
    if constexpr (Archive::is_loading) {
        const Status bound_status =
            tighten_summary_reader_bound(archive, summary.export_count > 0, summary.export_offset);
        if (!bound_status) {
            return bound_status;
        }
    }
    const Status import_count_status = archive.i32(summary.import_count);
    if (!import_count_status) {
        return import_count_status;
    }
    const Status import_offset_status = archive.i32(summary.import_offset);
    if (!import_offset_status) {
        return import_offset_status;
    }
    if constexpr (Archive::is_loading) {
        const Status bound_status =
            tighten_summary_reader_bound(archive, summary.import_count > 0, summary.import_offset);
        if (!bound_status) {
            return bound_status;
        }
    }
    if (archive.ue5_at_least(ue5_version::kVerseCells)) {
        if constexpr (Archive::is_loading) {
            if (record_offsets != nullptr) {
                record_offsets->cell_export_count = archive.position();
            }
        }
        const Status cell_export_count_status = archive.i32(summary.cell_export_count);
        if (!cell_export_count_status) {
            return cell_export_count_status;
        }
        const Status cell_export_offset_status = archive.i32(summary.cell_export_offset);
        if (!cell_export_offset_status) {
            return cell_export_offset_status;
        }
        if constexpr (Archive::is_loading) {
            if (record_offsets != nullptr) {
                record_offsets->cell_import_count = archive.position();
            }
        }
        const Status cell_import_count_status = archive.i32(summary.cell_import_count);
        if (!cell_import_count_status) {
            return cell_import_count_status;
        }
        const Status cell_import_offset_status = archive.i32(summary.cell_import_offset);
        if (!cell_import_offset_status) {
            return cell_import_offset_status;
        }
    }
    if (archive.ue5_at_least(ue5_version::kMetadataSerializationOffset)) {
        const Status metadata_status = archive.i32(summary.metadata_offset);
        if (!metadata_status) {
            return metadata_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status =
                tighten_summary_reader_bound(archive, true, summary.metadata_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    }
    const Status depends_status = archive.i32(summary.depends_offset);
    if (!depends_status) {
        return depends_status;
    }
    if constexpr (Archive::is_loading) {
        const Status bound_status = tighten_summary_reader_bound(
            archive, summary.export_count > 0, summary.depends_offset);
        if (!bound_status) {
            return bound_status;
        }
    }
    if (archive.ue4_at_least(ue4_version::kSoftPackageReferences)) {
        const Status count_status = archive.i32(summary.soft_package_references_count);
        if (!count_status) {
            return count_status;
        }
        const Status offset_status = archive.i32(summary.soft_package_references_offset);
        if (!offset_status) {
            return offset_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status = tighten_summary_reader_bound(
                archive, summary.soft_package_references_count > 0,
                summary.soft_package_references_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    }
    if (archive.ue4_at_least(ue4_version::kSearchableNames)) {
        const Status searchable_status = archive.i32(summary.searchable_names_offset);
        if (!searchable_status) {
            return searchable_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status =
                tighten_summary_reader_bound(archive, true, summary.searchable_names_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    }
    const Status thumbnail_status = archive.i32(summary.thumbnail_table_offset);
    if (!thumbnail_status) {
        return thumbnail_status;
    }
    if constexpr (Archive::is_loading) {
        const Status bound_status =
            tighten_summary_reader_bound(archive, true, summary.thumbnail_table_offset);
        if (!bound_status) {
            return bound_status;
        }
    }
    if (archive.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        const Status count_status = archive.i32(summary.import_type_hierarchies_count);
        if (!count_status) {
            return count_status;
        }
        const Status offset_status = archive.i32(summary.import_type_hierarchies_offset);
        if (!offset_status) {
            return offset_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status = tighten_summary_reader_bound(
                archive, summary.import_type_hierarchies_offset > 0,
                summary.import_type_hierarchies_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    }
    return {};
}

/**
 * Serializes the optional legacy GUID (when SavedHash is absent) and the
 * optional persistent/owner GUID fields.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status guid_fields(Archive& archive, Summary& summary, bool omit_filtered_fields) {
    if (!archive.ue5_at_least(GSavedHashGate)) {
        if constexpr (Archive::is_loading) {
            summary.has_legacy_guid = true;
        }
        const Status legacy_status = archive.guid(summary.legacy_guid);
        if (!legacy_status) {
            return legacy_status;
        }
    }
    if (!omit_filtered_fields && archive.ue4_at_least(ue4_version::kPackageOwner)) {
        if constexpr (Archive::is_loading) {
            summary.has_persistent_guid = true;
        }
        const Status persistent_status = archive.guid(summary.persistent_guid);
        if (!persistent_status) {
            return persistent_status;
        }
        if (archive.file_versions()->ue4 < ue4_version::kNonOuterPackageImport) {
            if constexpr (Archive::is_loading) {
                summary.has_owner_persistent_guid = true;
            }
            return archive.guid(summary.owner_persistent_guid);
        }
    }
    return {};
}

/**
 * Serializes the generation count and generation records.
 *
 * This is the authoritative generation block: on load it validates the
 * negative/limit/remaining-input bounds before resizing storage, matching the
 * original diagnostics; on save it validates the write-side count limit.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status generations_block(Archive& archive, Summary& summary) {
    if constexpr (Archive::is_loading) {
        const Status count_status = archive.i32(summary.generation_count);
        if (!count_status) {
            return count_status;
        }
        if (summary.generation_count < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "GenerationCount is negative", "summary"));
        }
        if (static_cast<std::uint64_t>(summary.generation_count) >
                archive.limits().max_section_entries ||
            static_cast<std::uint64_t>(summary.generation_count) >
                archive.remaining() / GGenerationRecordSizeBytes) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Generation records exceed remaining input",
                                              "summary"));
        }
        summary.generations.resize(static_cast<std::size_t>(summary.generation_count));
        for (std::int32_t index = 0; index < summary.generation_count; ++index) {
            GenerationInfo& generation = summary.generations[static_cast<std::size_t>(index)];
            const std::uint64_t generation_offset = archive.position();
            const Status export_count_status = archive.i32(generation.export_count);
            if (!export_count_status) {
                return export_count_status;
            }
            const Status name_count_status = archive.i32(generation.name_count);
            if (!name_count_status) {
                return name_count_status;
            }
            if (generation.export_count < 0 || generation.name_count < 0) {
                Error error = make_error(ErrorCategory::malformed_structure,
                                         "Generations[" + std::to_string(index) +
                                             "] contains a negative export or name count",
                                         "summary", generation_offset);
                error.path = "summary.Generations";
                error.limit = "minimum=0";
                return std::unexpected(std::move(error));
            }
        }
        return {};
    } else {
        if (summary.generations.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Too many generation records"));
        }
        const Status count_status =
            archive.i32(static_cast<std::int32_t>(summary.generations.size()));
        if (!count_status) {
            return count_status;
        }
        for (const GenerationInfo& generation : summary.generations) {
            const Status export_count_status = archive.i32(generation.export_count);
            if (!export_count_status) {
                return export_count_status;
            }
            const Status name_count_status = archive.i32(generation.name_count);
            if (!name_count_status) {
                return name_count_status;
            }
        }
        return {};
    }
}

/**
 * Serializes the engine version / legacy changelist block.
 *
 * On load raw engine versions are captured before historical correction; on
 * save the raw captured versions are written when present.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status engine_versions_block(Archive& archive, Summary& summary) {
    if (archive.ue4_at_least(ue4_version::kEngineVersionObject)) {
        if constexpr (Archive::is_loading) {
            const Status saved_status = archive.engine_version(summary.saved_by_engine_version);
            if (!saved_status) {
                return saved_status;
            }
            summary.has_saved_by_engine_version = true;
            summary.has_raw_saved_by_engine_version = true;
            summary.raw_saved_by_engine_version = summary.saved_by_engine_version;
            if (archive.ue4_at_least(ue4_version::kCompatibleEngineVersion)) {
                const Status compatible_status =
                    archive.engine_version(summary.compatible_with_engine_version);
                if (!compatible_status) {
                    return compatible_status;
                }
                summary.has_compatible_with_engine_version = true;
                summary.has_raw_compatible_with_engine_version = true;
                summary.raw_compatible_with_engine_version = summary.compatible_with_engine_version;
            } else {
                summary.has_compatible_with_engine_version = true;
                summary.compatible_with_engine_version = summary.saved_by_engine_version;
                summary.has_raw_compatible_with_engine_version = false;
            }
        } else {
            const EngineVersion& saved_version = summary.has_raw_saved_by_engine_version
                                                     ? summary.raw_saved_by_engine_version
                                                     : summary.saved_by_engine_version;
            const Status saved_status = archive.engine_version(saved_version);
            if (!saved_status) {
                return saved_status;
            }
            if (archive.ue4_at_least(ue4_version::kCompatibleEngineVersion)) {
                const EngineVersion& compatible_version =
                    summary.has_raw_compatible_with_engine_version
                        ? summary.raw_compatible_with_engine_version
                        : summary.compatible_with_engine_version;
                const Status compatible_status = archive.engine_version(compatible_version);
                if (!compatible_status) {
                    return compatible_status;
                }
            }
        }
        return {};
    }
    if constexpr (Archive::is_loading) {
        summary.has_legacy_engine_changelist = true;
        const Status changelist_status = archive.i32(summary.engine_changelist);
        if (!changelist_status) {
            return changelist_status;
        }
        summary.has_saved_by_engine_version = false;
        summary.has_compatible_with_engine_version = false;
    } else {
        const Status changelist_status = archive.i32(summary.engine_changelist);
        if (!changelist_status) {
            return changelist_status;
        }
    }
    return {};
}

/** Serializes the legacy CompressionFlags field. */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status compression_flags(Archive& archive, Summary& summary) {
    return archive.u32(summary.compression_flags);
}

/**
 * Serializes the compressed-chunk count and records on load.
 *
 * On save an empty chunk array (count 0) is always written because non-empty
 * legacy chunks are unsupported for serialization.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status compression_chunks_block(Archive& archive, Summary& summary,
                                std::uint64_t* count_offset = nullptr) {
    if constexpr (Archive::is_loading) {
        const std::uint64_t field_offset = archive.position();
        if (count_offset != nullptr) {
            *count_offset = field_offset;
        }
        std::int32_t count = 0;
        const Status count_status = archive.bounded_count(
            count, GCompressedChunkSizeBytes, archive.limits().max_section_entries,
            "compressed-chunks", BoundedCountWording::array);
        if (!count_status) {
            return count_status;
        }
        if (count != 0 && (summary.package_flags & package_flags::kForbiddenMask) == 0U) {
            Error error = make_error(ErrorCategory::unsupported_compression,
                                     "Non-empty legacy CompressedChunks array is unsupported "
                                     "(count " +
                                         std::to_string(count) + ")",
                                     "summary", field_offset);
            error.path = "summary.CompressedChunks";
            error.limit = "count=0";
            return std::unexpected(std::move(error));
        }
        summary.compressed_chunks.clear();
        if (count != 0) {
            summary.compressed_chunks.resize(static_cast<std::size_t>(count));
            for (CompressedChunk& chunk : summary.compressed_chunks) {
                const Status statuses[] = {
                    archive.i32(chunk.uncompressed_offset), archive.i32(chunk.uncompressed_size),
                    archive.i32(chunk.compressed_offset), archive.i32(chunk.compressed_size)};
                for (const Status& status : statuses) {
                    if (!status) {
                        return status;
                    }
                }
            }
        }
        return {};
    } else {
        return archive.i32(0);
    }
}

/** Serializes PackageSource. */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status package_source_block(Archive& archive, Summary& summary) {
    return archive.u32(summary.package_source);
}

/** Serializes the AdditionalPackagesToCook count and strings. */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status cook_packages_block(Archive& archive, Summary& summary) {
    if constexpr (Archive::is_loading) {
        std::int32_t count = 0;
        const Status count_status = archive.bounded_count(
            count, GFStringMinimumSizeBytes, archive.limits().max_section_entries,
            "additional-packages-to-cook", BoundedCountWording::array);
        if (!count_status) {
            return count_status;
        }
        summary.additional_packages_to_cook.clear();
        summary.additional_packages_to_cook.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            FString entry;
            const Status entry_status = archive.fstring(entry);
            if (!entry_status) {
                return entry_status;
            }
            summary.additional_packages_to_cook.push_back(std::move(entry));
        }
        return {};
    } else {
        if (summary.additional_packages_to_cook.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Too many AdditionalPackagesToCook entries"));
        }
        const Status count_status =
            archive.i32(static_cast<std::int32_t>(summary.additional_packages_to_cook.size()));
        if (!count_status) {
            return count_status;
        }
        for (const FString& entry : summary.additional_packages_to_cook) {
            const Status entry_status = archive.fstring(entry);
            if (!entry_status) {
                return entry_status;
            }
        }
        return {};
    }
}

/**
 * Serializes the chunk-id tail of the summary.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status chunks_block(Archive& archive, Summary& summary) {
    if (archive.ue4_at_least(ue4_version::kChunkIdsArray)) {
        if constexpr (Archive::is_loading) {
            std::int32_t count = 0;
            const Status count_status =
                archive.bounded_count(count, GInt32SizeBytes, archive.limits().max_section_entries,
                                      "chunk-ids", BoundedCountWording::array);
            if (!count_status) {
                return count_status;
            }
            summary.chunk_ids.resize(static_cast<std::size_t>(count));
            for (std::int32_t& chunk_id : summary.chunk_ids) {
                const Status id_status = archive.i32(chunk_id);
                if (!id_status) {
                    return id_status;
                }
            }
            return {};
        } else {
            if (summary.chunk_ids.size() >
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument, "Too many ChunkIDs"));
            }
            const Status count_status =
                archive.i32(static_cast<std::int32_t>(summary.chunk_ids.size()));
            if (!count_status) {
                return count_status;
            }
            for (std::int32_t chunk_id : summary.chunk_ids) {
                const Status id_status = archive.i32(chunk_id);
                if (!id_status) {
                    return id_status;
                }
            }
            return {};
        }
    }
    if (archive.ue4_at_least(ue4_version::kAddedChunkId)) {
        if constexpr (Archive::is_loading) {
            summary.has_legacy_chunk_id = true;
            const Status id_status = archive.i32(summary.legacy_chunk_id);
            if (!id_status) {
                return id_status;
            }
            if (summary.legacy_chunk_id < 0) {
                summary.chunk_ids.clear();
            } else {
                summary.chunk_ids.push_back(summary.legacy_chunk_id);
            }
            return {};
        } else {
            const std::int32_t legacy = summary.has_legacy_chunk_id ? summary.legacy_chunk_id : 0;
            return archive.i32(legacy);
        }
    }
    return {};
}

/**
 * Serializes the preload dependency fields, names-referenced count, payload TOC
 * offset and data resource offset (the final summary field run).
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status trailing_fields(Archive& archive, Summary& summary,
                       std::uint64_t* data_resource_field_offset = nullptr) {
    if (archive.ue4_at_least(ue4_version::kPreloadDependencies)) {
        const Status count_status = archive.i32(summary.preload_dependency_count);
        if (!count_status) {
            return count_status;
        }
        const Status offset_status = archive.i32(summary.preload_dependency_offset);
        if (!offset_status) {
            return offset_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status = tighten_summary_reader_bound(
                archive, summary.preload_dependency_count > 0,
                summary.preload_dependency_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    } else if constexpr (Archive::is_loading) {
        summary.preload_dependency_count = GAbsentOffsetSentinel;
    }
    if (archive.ue5_at_least(ue5_version::kNamesReferencedFromExportData)) {
        const Status count_status = archive.i32(summary.names_referenced_from_export_data_count);
        if (!count_status) {
            return count_status;
        }
    } else if constexpr (Archive::is_loading) {
        summary.names_referenced_from_export_data_count = summary.name_count;
    }
    if (archive.ue5_at_least(ue5_version::kPayloadToc)) {
        const Status toc_status = archive.i64(summary.payload_toc_offset);
        if (!toc_status) {
            return toc_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status =
                tighten_summary_reader_bound(archive, summary.payload_toc_offset > 0,
                                             summary.payload_toc_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    } else if constexpr (Archive::is_loading) {
        summary.payload_toc_offset = GAbsentOffsetSentinel;
    }
    if (archive.ue5_at_least(ue5_version::kDataResources)) {
        if constexpr (Archive::is_loading) {
            if (data_resource_field_offset != nullptr) {
                *data_resource_field_offset = archive.position();
            }
        }
        const Status resource_status = archive.i32(summary.data_resource_offset);
        if (!resource_status) {
            return resource_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status =
                tighten_summary_reader_bound(archive, summary.data_resource_offset > 0,
                                             summary.data_resource_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    } else if constexpr (Archive::is_loading) {
        summary.data_resource_offset = GAbsentOffsetSentinel;
    }
    return {};
}

/**
 * Serializes the post-cook tail through DataResourceOffset.
 *
 * Covers optional TextureAllocations, AssetRegistryDataOffset,
 * BulkDataStartOffset, optional WorldTileInfoDataOffset, chunk ids, preload
 * dependency fields, names-referenced count, payload TOC and data resource
 * offset. Load-only side effects (texture flag, legacy chunk flag, absent
 * sentinels and data resource offset capture) are applied here.
 */
template <SerializationArchive Archive, PackageSummaryLike Summary>
Status tail_fields_block(Archive& archive, Summary& summary,
                         std::uint64_t* data_resource_field_offset = nullptr) {
    if (archive.file_versions()->legacy_file_version > GLegacyWithTextureAllocations) {
        if constexpr (Archive::is_loading) {
            summary.has_num_texture_allocations = true;
        }
        const Status texture_status = archive.i32(summary.num_texture_allocations);
        if (!texture_status) {
            return texture_status;
        }
    }
    const Status registry_status = archive.i32(summary.asset_registry_data_offset);
    if (!registry_status) {
        return registry_status;
    }
    if constexpr (Archive::is_loading) {
        const Status bound_status = tighten_summary_reader_bound(
            archive, summary.asset_registry_data_offset > 0, summary.asset_registry_data_offset);
        if (!bound_status) {
            return bound_status;
        }
    }
    const Status bulk_status = archive.i64(summary.bulk_data_start_offset);
    if (!bulk_status) {
        return bulk_status;
    }
    if constexpr (Archive::is_loading) {
        const Status bound_status =
            tighten_summary_reader_bound(archive, summary.bulk_data_start_offset > 0,
                                         summary.bulk_data_start_offset);
        if (!bound_status) {
            return bound_status;
        }
    }
    if (archive.ue4_at_least(ue4_version::kWorldLevelInfo)) {
        const Status world_tile_status = archive.i32(summary.world_tile_info_data_offset);
        if (!world_tile_status) {
            return world_tile_status;
        }
        if constexpr (Archive::is_loading) {
            const Status bound_status = tighten_summary_reader_bound(
                archive, summary.world_tile_info_data_offset > 0,
                summary.world_tile_info_data_offset);
            if (!bound_status) {
                return bound_status;
            }
        }
    }
    const Status chunks_status = chunks_block(archive, summary);
    if (!chunks_status) {
        return chunks_status;
    }
    return trailing_fields(archive, summary, data_resource_field_offset);
}

} // namespace summary_fields

} // namespace libuasset
