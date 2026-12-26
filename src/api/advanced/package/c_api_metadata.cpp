#include <libuasset/advanced/package/metadata.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "package/package.h"
#include "package/package_summary.h"

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/** Maximum bits in a 32-bit package flag mask. */
constexpr std::uint32_t kFlagBitCount = 32U;
/** Bits per hexadecimal digit. */
constexpr unsigned kHexDigitBits = 4U;
/** Mask for one hexadecimal digit. */
constexpr std::uint32_t kHexDigitMask = 0x0FU;
/** Number of hexadecimal digits in a 32-bit formatted value. */
constexpr int kHexU32Digits = 8;

struct FlagDescriptor {
    std::uint32_t bit;
    const char* name;
};

const std::array<FlagDescriptor, 27>& package_flag_descriptors() {
    static const std::array<FlagDescriptor, 27> kFlags = {{
        {libuasset::package_flags::kNewlyCreated, "PKG_NewlyCreated"},
        {libuasset::package_flags::kClientOptional, "PKG_ClientOptional"},
        {libuasset::package_flags::kServerSideOnly, "PKG_ServerSideOnly"},
        {libuasset::package_flags::kCompiledIn, "PKG_CompiledIn"},
        {libuasset::package_flags::kForDiffing, "PKG_ForDiffing"},
        {libuasset::package_flags::kEditorOnly, "PKG_EditorOnly"},
        {libuasset::package_flags::kDeveloper, "PKG_Developer"},
        {libuasset::package_flags::kUncookedOnly, "PKG_UncookedOnly"},
        {libuasset::package_flags::kCooked, "PKG_Cooked"},
        {libuasset::package_flags::kContainsNoAsset, "PKG_ContainsNoAsset"},
        {libuasset::package_flags::kNotExternallyReferenceable, "PKG_NotExternallyReferenceable"},
        {libuasset::package_flags::kAccessSpecifierEpicInternal, "PKG_AccessSpecifierEpicInternal"},
        {libuasset::package_flags::kUnversionedProperties, "PKG_UnversionedProperties"},
        {libuasset::package_flags::kContainsMapData, "PKG_ContainsMapData"},
        {libuasset::package_flags::kIsSaving, "PKG_IsSaving"},
        {libuasset::package_flags::kCompiling, "PKG_Compiling"},
        {libuasset::package_flags::kContainsMap, "PKG_ContainsMap"},
        {libuasset::package_flags::kRequiresLocalizationGather, "PKG_RequiresLocalizationGather"},
        {libuasset::package_flags::kLoadUncooked, "PKG_LoadUncooked"},
        {libuasset::package_flags::kPlayInEditor, "PKG_PlayInEditor"},
        {libuasset::package_flags::kContainsScript, "PKG_ContainsScript"},
        {libuasset::package_flags::kDisallowExport, "PKG_DisallowExport"},
        {libuasset::package_flags::kCookGenerated, "PKG_CookGenerated"},
        {libuasset::package_flags::kRuntimeGenerated, "PKG_RuntimeGenerated"},
        {libuasset::package_flags::kReloadingForCooker, "PKG_ReloadingForCooker"},
        {libuasset::package_flags::kFilterEditorOnly, "PKG_FilterEditorOnly"},
        {libuasset::package_flags::kNone, "PKG_None"},
    }};
    return kFlags;
}

/**
 * Formats an unsigned 32-bit value as eight uppercase hexadecimal digits.
 *
 * @param value Value to format.
 * @return Hexadecimal string without a "0x" prefix.
 */
std::string hex_u32_upper(std::uint32_t value) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    std::string out(static_cast<std::size_t>(kHexU32Digits), '0');
    for (int index = kHexU32Digits - 1; index >= 0; --index) {
        const unsigned shift = static_cast<unsigned>(index) * kHexDigitBits;
        out[static_cast<std::size_t>(kHexU32Digits - 1 - index)] =
            kDigits[(value >> shift) & kHexDigitMask];
    }
    return out;
}

/**
 * Counts set bits in a logical bit array within its declared bit count.
 *
 * @param bits Bit array to count.
 * @return Number of set bits.
 */
std::uint32_t count_set_bits(const libuasset::BitArray& bits) {
    std::uint32_t count = 0U;
    for (std::int32_t index = 0; index < bits.num_bits; ++index) {
        if (bits.get(index)) {
            ++count;
        }
    }
    return count;
}

struct SectionDescriptor {
    const char* name;
    bool present;
    std::uint64_t offset;
    std::uint64_t end;
};

/**
 * Builds the ordered list of named package sections and their ranges.
 *
 * @param package Parsed package to inspect.
 * @return Section descriptor list.
 */
std::vector<SectionDescriptor> collect_sections(const libuasset::Package& package) {
    std::vector<SectionDescriptor> sections;
    sections.push_back(SectionDescriptor{"summary", true, 0U, package.summary.summary_end_offset});
    sections.push_back(
        SectionDescriptor{"offset table", package.offset_table.present,
                          package.offset_table.present ? package.offset_table.offset : 0U,
                          package.offset_table.present ? package.offset_table.end_offset : 0U});
    sections.push_back(SectionDescriptor{"name table", package.name_range.present,
                                         package.name_range.offset, package.name_range.end});
    sections.push_back(SectionDescriptor{"soft object paths", package.soft_path_range.present,
                                         package.soft_path_range.offset,
                                         package.soft_path_range.end});
    sections.push_back(SectionDescriptor{"gatherable text", package.gatherable_range.present,
                                         package.gatherable_range.offset,
                                         package.gatherable_range.end});
    sections.push_back(SectionDescriptor{"package metadata", package.metadata_range.present,
                                         package.metadata_range.offset,
                                         package.metadata_range.end});
    sections.push_back(SectionDescriptor{"import table", package.import_range.present,
                                         package.import_range.offset, package.import_range.end});
    sections.push_back(SectionDescriptor{"export table", package.export_range.present,
                                         package.export_range.offset, package.export_range.end});
    sections.push_back(SectionDescriptor{"depends map", package.depends_range.present,
                                         package.depends_range.offset, package.depends_range.end});
    sections.push_back(SectionDescriptor{"soft package references", package.soft_ref_range.present,
                                         package.soft_ref_range.offset,
                                         package.soft_ref_range.end});
    sections.push_back(SectionDescriptor{"searchable names", package.searchable_range.present,
                                         package.searchable_range.offset,
                                         package.searchable_range.end});
    sections.push_back(SectionDescriptor{"import type hierarchies", package.ith_range.present,
                                         package.ith_range.offset, package.ith_range.end});
    sections.push_back(SectionDescriptor{"thumbnail table", package.thumbnail_table_range.present,
                                         package.thumbnail_table_range.offset,
                                         package.thumbnail_table_range.end});
    sections.push_back(SectionDescriptor{"asset registry", package.registry_main_range.present,
                                         package.registry_main_range.offset,
                                         package.registry_main_range.end});
    sections.push_back(
        SectionDescriptor{"asset registry dependencies", package.registry_dep_range.present,
                          package.registry_dep_range.offset, package.registry_dep_range.end});
    sections.push_back(SectionDescriptor{"world tile info", package.world_tile_range.present,
                                         package.world_tile_range.offset,
                                         package.world_tile_range.end});
    sections.push_back(SectionDescriptor{"preload dependencies", package.preload_range.present,
                                         package.preload_range.offset, package.preload_range.end});
    const std::uint64_t trailer_end =
        package.trailer.present ? package.trailer.offset + package.trailer.trailer_length : 0U;
    sections.push_back(SectionDescriptor{"package trailer", package.trailer.present,
                                         package.trailer.present ? package.trailer.offset : 0U,
                                         trailer_end});
    sections.push_back(
        SectionDescriptor{"end tag", true, package.end_tag_offset, package.end_tag_offset + 4U});
    return sections;
}

} // namespace

extern "C" {

uasset_status uasset_package_get_details(uasset_package* package, uasset_package_details* out_details,
                                 uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected package details failure", [&]() -> uasset_status {
            if (package == nullptr || out_details == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output details must be non-NULL");
            }
            std::memset(out_details, 0, sizeof(*out_details));
            out_details->struct_size = static_cast<std::uint32_t>(sizeof(uasset_package_details));
            const libuasset::Package& p = package->package;
            const libuasset::PackageSummary& summary = p.summary;

            out_details->file_size = static_cast<std::uint64_t>(p.original_bytes.size());
            out_details->package_tag = summary.tag;
            out_details->raw_legacy_file_version = summary.raw_legacy_file_version;
            out_details->package_source = summary.package_source;
            out_details->compression_flags = summary.compression_flags;
            out_details->compressed_chunk_count =
                static_cast<std::uint32_t>(summary.compressed_chunks.size());
            out_details->additional_package_count =
                static_cast<std::uint32_t>(summary.additional_packages_to_cook.size());
            out_details->chunk_id_count = static_cast<std::uint32_t>(summary.chunk_ids.size());
            out_details->legacy_chunk_id = summary.legacy_chunk_id;
            out_details->cell_export_count = summary.cell_export_count;
            out_details->cell_import_count = summary.cell_import_count;
            out_details->cell_export_offset = static_cast<std::uint64_t>(
                summary.cell_export_offset > 0 ? summary.cell_export_offset : 0);
            out_details->cell_import_offset = static_cast<std::uint64_t>(
                summary.cell_import_offset > 0 ? summary.cell_import_offset : 0);
            std::uint32_t depends_entries = 0U;
            for (const std::vector<std::int32_t>& dependencies :
                 p.depends_map.export_dependencies) {
                depends_entries += static_cast<std::uint32_t>(dependencies.size());
            }
            out_details->depends_entry_count = depends_entries;
            out_details->generation_count = static_cast<std::uint32_t>(summary.generations.size());
            for (const libuasset::Diagnostic& diagnostic : p.diagnostics.items()) {
                if (diagnostic.severity == libuasset::Severity::info) {
                    ++out_details->diagnostic_info_count;
                } else if (diagnostic.severity == libuasset::Severity::warning) {
                    ++out_details->diagnostic_warning_count;
                } else {
                    ++out_details->diagnostic_error_count;
                }
            }
            out_details->gatherable_text_count =
                static_cast<std::uint32_t>(p.gatherable_text.entries.size());
            out_details->metadata_object_entry_count =
                static_cast<std::uint32_t>(p.metadata.object_entries.size());
            out_details->metadata_root_entry_count =
                static_cast<std::uint32_t>(p.metadata.root_entries.size());
            out_details->searchable_name_entry_count =
                static_cast<std::uint32_t>(p.searchable_names.entries.size());
            std::uint32_t searchable_name_total = 0U;
            for (const libuasset::SearchableNameEntry& entry : p.searchable_names.entries) {
                searchable_name_total += static_cast<std::uint32_t>(entry.names.size());
            }
            out_details->searchable_name_total_count = searchable_name_total;
            out_details->thumbnail_count = static_cast<std::uint32_t>(p.thumbnails.entries.size());
            std::uint64_t thumbnail_bytes = 0U;
            for (const libuasset::ThumbnailTableEntry& entry : p.thumbnails.entries) {
                thumbnail_bytes +=
                    static_cast<std::uint64_t>(entry.thumbnail.compressed_data.size());
            }
            out_details->thumbnail_payload_bytes = thumbnail_bytes;
            out_details->asset_registry_object_count =
                static_cast<std::uint32_t>(p.asset_registry.objects.size());
            std::uint32_t registry_tags = 0U;
            for (const libuasset::RegistryObjectEntry& entry : p.asset_registry.objects) {
                registry_tags += static_cast<std::uint32_t>(entry.tags.size());
            }
            out_details->asset_registry_tag_total_count = registry_tags;
            out_details->asset_registry_extra_dependency_count = static_cast<std::uint32_t>(
                p.asset_registry.dependency.extra_package_dependencies.size());
            out_details->asset_registry_import_used_bits =
                count_set_bits(p.asset_registry.dependency.import_used_in_game);
            out_details->asset_registry_import_used_bit_count =
                p.asset_registry.dependency.import_used_in_game.num_bits;
            out_details->asset_registry_soft_package_used_bits =
                count_set_bits(p.asset_registry.dependency.soft_package_used_in_game);
            out_details->asset_registry_soft_package_used_bit_count =
                p.asset_registry.dependency.soft_package_used_in_game.num_bits;
            out_details->asset_registry_dependency_data_offset =
                p.asset_registry.dependency_data_offset;
            out_details->import_type_hierarchy_count =
                static_cast<std::uint32_t>(p.import_type_hierarchies.entries.size());
            out_details->offset_table_row_count =
                static_cast<std::uint32_t>(p.offset_table.rows.size());
            out_details->offset_table_nested_count =
                static_cast<std::uint32_t>(p.offset_table.table_offsets.size());
            out_details->offset_table_version = p.offset_table.version;
            out_details->offset_table_entry_size = p.offset_table.entry_size;
            out_details->offset_table_overflow_offset = p.offset_table.overflow_offset;
            out_details->offset_table_end_offset = p.offset_table.end_offset;
            out_details->trailer_entry_count = static_cast<std::uint32_t>(p.trailer.entries.size());
            out_details->trailer_version = p.trailer.version;
            out_details->trailer_header_length = p.trailer.header_length;
            out_details->trailer_num_payloads = p.trailer.num_payloads;
            out_details->trailer_payloads_data_length = p.trailer.payloads_data_length;
            out_details->trailer_length = p.trailer.trailer_length;
            out_details->trailer_offset = p.trailer.offset;
            out_details->world_tile_lod_count =
                static_cast<std::uint32_t>(p.world_tile_info.info.lod_info.size());
            out_details->summary_end_offset = summary.summary_end_offset;
            out_details->end_tag_offset = p.end_tag_offset;
            out_details->packed_offset_table_offset =
                summary.legacy_unpacked.had_packed_offset
                    ? static_cast<std::uint64_t>(summary.legacy_unpacked.offset_table_offset)
                    : 0U;
            if (summary.bulk_data_start_offset > 0 &&
                static_cast<std::uint64_t>(summary.bulk_data_start_offset) <= p.end_tag_offset) {
                out_details->bulk_data_region_size =
                    p.end_tag_offset - static_cast<std::uint64_t>(summary.bulk_data_start_offset);
            }
            out_details->legacy_engine_changelist = summary.engine_changelist;
            out_details->num_texture_allocations = summary.num_texture_allocations;
            out_details->preload_dependency_count = summary.preload_dependency_count;
            out_details->preload_dependency_loaded_count =
                static_cast<std::uint32_t>(p.preload_dependencies.size());
            out_details->names_referenced_from_export_data_count =
                summary.names_referenced_from_export_data_count;

            out_details->byte_swapped = p.byte_swapped ? 1U : 0U;
            out_details->is_cooked =
                (summary.package_flags & libuasset::package_flags::kCooked) != 0U;
            out_details->is_editor_only =
                (summary.package_flags & libuasset::package_flags::kEditorOnly) != 0U;
            out_details->is_filter_editor_only = summary.is_filter_editor_only() ? 1U : 0U;
            out_details->is_unversioned =
                (summary.package_flags & libuasset::package_flags::kUnversionedProperties) != 0U;
            out_details->contains_map =
                (summary.package_flags & libuasset::package_flags::kContainsMap) != 0U;
            out_details->contains_map_data =
                (summary.package_flags & libuasset::package_flags::kContainsMapData) != 0U;
            out_details->contains_no_asset =
                (summary.package_flags & libuasset::package_flags::kContainsNoAsset) != 0U;
            out_details->contains_script =
                (summary.package_flags & libuasset::package_flags::kContainsScript) != 0U;
            out_details->has_legacy_guid = summary.has_legacy_guid ? 1U : 0U;
            out_details->has_persistent_guid = summary.has_persistent_guid ? 1U : 0U;
            out_details->has_owner_persistent_guid = summary.has_owner_persistent_guid ? 1U : 0U;
            out_details->has_packed_offset_table =
                summary.legacy_unpacked.had_packed_offset ? 1U : 0U;
            out_details->has_legacy_engine_changelist =
                summary.has_legacy_engine_changelist ? 1U : 0U;
            out_details->has_num_texture_allocations =
                summary.has_num_texture_allocations ? 1U : 0U;
            out_details->has_legacy_chunk_id = summary.has_legacy_chunk_id ? 1U : 0U;
            out_details->has_asset_registry = p.asset_registry.present ? 1U : 0U;
            out_details->has_asset_registry_dependency =
                p.asset_registry.dependency.present ? 1U : 0U;
            out_details->has_asset_registry_dependency_offset_field =
                p.asset_registry.has_dependency_offset_field ? 1U : 0U;
            out_details->has_package_trailer = p.has_trailer ? 1U : 0U;
            out_details->has_world_tile = p.world_tile_info.present ? 1U : 0U;
            out_details->has_offset_table = p.offset_table.present ? 1U : 0U;
            out_details->has_saved_hash = summary.has_saved_hash ? 1U : 0U;
            out_details->saved_hash_verified = p.saved_hash_verified ? 1U : 0U;
            out_details->has_saved_engine_version = summary.has_saved_by_engine_version ? 1U : 0U;
            out_details->has_compatible_engine_version =
                summary.has_compatible_with_engine_version ? 1U : 0U;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_section(uasset_package* package, uint32_t index, uasset_string* out_name,
                                 uasset_section_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected package section failure", [&]() -> uasset_status {
            if (package == nullptr || out_name == nullptr || out_info == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package, output name and section info must be non-NULL");
            }
            const std::vector<SectionDescriptor> sections = collect_sections(package->package);
            if (index >= sections.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Section index is out of range");
            }
            const SectionDescriptor& section = sections[index];
            uasset_section_info staged_info;
            std::memset(&staged_info, 0, sizeof(staged_info));
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(uasset_section_info));
            staged_info.present = section.present ? 1U : 0U;
            staged_info.offset = section.offset;
            staged_info.end_offset = section.end;
            staged_info.size = section.end >= section.offset ? section.end - section.offset : 0U;
            const uasset_status string_status = make_uasset_string(section.name, out_name, error);
            if (string_status != UASSET_OK) {
                return string_status;
            }
            *out_info = staged_info;
            return UASSET_OK;
        });
}

uint32_t uasset_package_section_count(uasset_package* package) {
    if (package == nullptr) {
        return 0U;
    }
    try {
        return static_cast<uint32_t>(collect_sections(package->package).size());
    } catch (...) {
        return 0U;
    }
}

uasset_status uasset_package_get_package_name(uasset_package* package, uasset_string* out_name, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected package name failure", [&]() -> uasset_status {
            if (package == nullptr || out_name == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            return make_uasset_string(package->package.summary.package_name.to_utf8(), out_name, error);
        });
}

uasset_status uasset_package_get_localization_id(uasset_package* package, uasset_string* out_id, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected localization ID failure", [&]() -> uasset_status {
            if (package == nullptr || out_id == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            return make_uasset_string(package->package.summary.localization_id.to_utf8(), out_id,
                                  error);
        });
}

uasset_status uasset_package_describe_flags(uasset_package* package, uint32_t flags, uasset_string* out_names,
                                    uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected package flag formatting failure", [&]() -> uasset_status {
            if (package == nullptr || out_names == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            std::string names;
            if (flags == 0U) {
                names = "PKG_None";
            } else {
                const std::array<FlagDescriptor, 27>& descriptors = package_flag_descriptors();
                for (const FlagDescriptor& descriptor : descriptors) {
                    if (descriptor.bit != 0U && (flags & descriptor.bit) != 0U) {
                        if (!names.empty()) {
                            names += ", ";
                        }
                        names += descriptor.name;
                    }
                }
                for (std::uint32_t bit = 0U; bit < kFlagBitCount; ++bit) {
                    const std::uint32_t value = 1U << bit;
                    if ((flags & value) == 0U) {
                        continue;
                    }
                    bool known = false;
                    for (const FlagDescriptor& descriptor : descriptors) {
                        if (descriptor.bit == value) {
                            known = true;
                            break;
                        }
                    }
                    if (!known) {
                        if (!names.empty()) {
                            names += ", ";
                        }
                        names += "UNKNOWN_0x" + hex_u32_upper(value);
                    }
                }
            }
            return make_uasset_string(names, out_names, error);
        });
}

uasset_status uasset_package_get_engine_version(uasset_package* package, uasset_engine_version_kind kind,
                                        uasset_engine_version_info* out_info, uasset_string* out_branch,
                                        uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected engine version read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_branch == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const auto kind_bits = enum_storage_bits(kind);
            if (kind_bits != static_cast<std::underlying_type_t<uasset_engine_version_kind>>(
                                 UASSET_ENGINE_VERSION_SAVED) &&
                kind_bits != static_cast<std::underlying_type_t<uasset_engine_version_kind>>(
                                 UASSET_ENGINE_VERSION_COMPATIBLE) &&
                kind_bits != static_cast<std::underlying_type_t<uasset_engine_version_kind>>(
                                 UASSET_ENGINE_VERSION_RAW_SAVED) &&
                kind_bits != static_cast<std::underlying_type_t<uasset_engine_version_kind>>(
                                 UASSET_ENGINE_VERSION_RAW_COMPATIBLE)) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Engine version kind is invalid");
            }
            const uasset_engine_version_kind checked_kind =
                static_cast<uasset_engine_version_kind>(kind_bits);
            const libuasset::PackageSummary& summary = package->package.summary;
            if (checked_kind == UASSET_ENGINE_VERSION_RAW_SAVED ||
                checked_kind == UASSET_ENGINE_VERSION_RAW_COMPATIBLE) {
                try {
                    const bool raw_saved = checked_kind == UASSET_ENGINE_VERSION_RAW_SAVED;
                    const bool raw_present = raw_saved
                                                 ? summary.has_raw_saved_by_engine_version
                                                 : summary.has_raw_compatible_with_engine_version;
                    const libuasset::EngineVersion& raw =
                        raw_saved ? summary.raw_saved_by_engine_version
                                  : summary.raw_compatible_with_engine_version;
                    uasset_engine_version_info staged_info;
                    std::memset(&staged_info, 0, sizeof(staged_info));
                    staged_info.struct_size =
                        static_cast<std::uint32_t>(sizeof(uasset_engine_version_info));
                    staged_info.present = raw_present ? 1U : 0U;
                    if (raw_present) {
                        staged_info.major = raw.major;
                        staged_info.minor = raw.minor;
                        staged_info.patch = raw.patch;
                        staged_info.is_licensee_build = raw.is_licensee_build() ? 1U : 0U;
                        staged_info.changelist = raw.changelist;
                        staged_info.changelist_number = raw.changelist_number();
                    }
                    const std::string raw_branch =
                        raw_present ? raw.branch.to_utf8() : std::string();
                    const uasset_status string_status = make_uasset_string(raw_branch, out_branch, error);
                    if (string_status != UASSET_OK) {
                        return string_status;
                    }
                    *out_info = staged_info;
                    return UASSET_OK;
                } catch (const std::bad_alloc&) {
                    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                             "Failed to allocate raw engine version result",
                                             "engine-version");
                }
            }
            const bool saved = checked_kind == UASSET_ENGINE_VERSION_SAVED;
            const bool derived =
                summary.has_legacy_engine_changelist && summary.engine_changelist != 0;
            const bool present = derived || (saved ? summary.has_saved_by_engine_version
                                                   : summary.has_compatible_with_engine_version);
            // The pre-336 wire layout stores only a changelist. Compatible defaults
            // to Saved in that layout, but neither full version field was on disk.
            // Synthesize the consumer's view without rewriting the summary's raw
            // presence flags or bytes; zero still represents no recorded version.
            libuasset::EngineVersion legacy{};
            if (derived) {
                legacy.major = 4;
                legacy.changelist = static_cast<std::uint32_t>(summary.engine_changelist);
            }
            const auto& stored =
                saved ? summary.saved_by_engine_version : summary.compatible_with_engine_version;
            const auto& version = derived ? legacy : stored;
            uasset_engine_version_info staged_info;
            std::memset(&staged_info, 0, sizeof(staged_info));
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(uasset_engine_version_info));
            staged_info.present = present ? 1U : 0U;
            if (present) {
                staged_info.major = version.major;
                staged_info.minor = version.minor;
                staged_info.patch = version.patch;
                staged_info.is_licensee_build = version.is_licensee_build() ? 1U : 0U;
                staged_info.changelist = version.changelist;
                staged_info.changelist_number = version.changelist_number();
            }
            const std::string branch = present ? version.branch.to_utf8() : std::string();
            const uasset_status string_status = make_uasset_string(branch, out_branch, error);
            if (string_status != UASSET_OK) {
                return string_status;
            }
            *out_info = staged_info;
            return UASSET_OK;
        });
}

uasset_status uasset_engine_version_is_compatible(const uasset_engine_version_info* compatible,
                                          const uasset_engine_version_info* engine,
                                          uint8_t* out_compatible, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected engine version comparison failure", [&]() -> uasset_status {
            if (compatible == nullptr || engine == nullptr || out_compatible == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Compatible version, engine version and output must be non-NULL");
            }
            if (compatible->struct_size != 0U &&
                compatible->struct_size < sizeof(uasset_engine_version_info)) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Compatible engine version struct_size is too small");
            }
            if (engine->struct_size != 0U && engine->struct_size < sizeof(uasset_engine_version_info)) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Engine version struct_size is too small");
            }
            libuasset::EngineVersion compatible_version;
            compatible_version.major = compatible->major;
            compatible_version.minor = compatible->minor;
            compatible_version.patch = compatible->patch;
            compatible_version.changelist = compatible->changelist;
            libuasset::EngineVersion engine_version;
            engine_version.major = engine->major;
            engine_version.minor = engine->minor;
            engine_version.patch = engine->patch;
            engine_version.changelist = engine->changelist;
            *out_compatible =
                libuasset::engine_version_is_compatible(compatible_version, engine_version) ? 1U
                                                                                            : 0U;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_guid(uasset_package* package, uasset_guid_kind kind, uasset_guid_info* out_info,
                              uasset_string* out_formatted, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected package GUID read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_formatted == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const auto kind_bits = enum_storage_bits(kind);
            const auto legacy_kind =
                static_cast<std::underlying_type_t<uasset_guid_kind>>(UASSET_GUID_LEGACY);
            const auto persistent_kind =
                static_cast<std::underlying_type_t<uasset_guid_kind>>(UASSET_GUID_PERSISTENT);
            const auto owner_kind =
                static_cast<std::underlying_type_t<uasset_guid_kind>>(UASSET_GUID_OWNER);
            if (kind_bits != legacy_kind && kind_bits != persistent_kind &&
                kind_bits != owner_kind) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument, "GUID kind is invalid");
            }
            const uasset_guid_kind checked_kind = static_cast<uasset_guid_kind>(kind_bits);
            const libuasset::PackageSummary& summary = package->package.summary;
            const libuasset::Guid* guid = nullptr;
            bool present = false;
            if (checked_kind == UASSET_GUID_LEGACY) {
                guid = &summary.legacy_guid;
                present = summary.has_legacy_guid;
            } else if (checked_kind == UASSET_GUID_PERSISTENT) {
                guid = &summary.persistent_guid;
                present = summary.has_persistent_guid;
            } else {
                guid = &summary.owner_persistent_guid;
                present = summary.has_owner_persistent_guid;
            }
            uasset_guid_info staged_info;
            std::memset(&staged_info, 0, sizeof(staged_info));
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(uasset_guid_info));
            staged_info.present = present ? 1U : 0U;
            std::string formatted;
            if (present && guid != nullptr) {
                staged_info.a = guid->a;
                staged_info.b = guid->b;
                staged_info.c = guid->c;
                staged_info.d = guid->d;
                formatted = guid->to_string();
            }
            const uasset_status string_status = make_uasset_string(formatted, out_formatted, error);
            if (string_status != UASSET_OK) {
                return string_status;
            }
            *out_info = staged_info;
            return UASSET_OK;
        });
}

uint32_t uasset_package_generation_count(uasset_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.summary.generations.size());
}

uasset_status uasset_package_get_generation(uasset_package* package, uint32_t index,
                                    uasset_generation_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected generation read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output generation info must be non-NULL");
            }
            if (index >= package->package.summary.generations.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Generation index is out of range");
            }
            const libuasset::GenerationInfo& generation =
                package->package.summary.generations[index];
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(uasset_generation_info));
            out_info->export_count = generation.export_count;
            out_info->name_count = generation.name_count;
            return UASSET_OK;
        });
}

uint32_t uasset_package_custom_version_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.summary.custom_versions.size());
}

uasset_status uasset_package_get_custom_version(uasset_package* package, uint32_t index,
                                        uasset_custom_version_info* out_info, uasset_string* out_key,
                                        uasset_string* out_friendly_name,
                                        uasset_string* out_registered_name, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected custom version read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_key == nullptr ||
                out_friendly_name == nullptr || out_registered_name == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::CustomVersionEntry>& entries =
                package->package.summary.custom_versions.entries();
            if (index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Custom version index is out of range");
            }
            const libuasset::CustomVersionEntry& entry = entries[index];
            uasset_custom_version_info staged_info;
            std::memset(&staged_info, 0, sizeof(staged_info));
            staged_info.struct_size = static_cast<std::uint32_t>(sizeof(uasset_custom_version_info));
            staged_info.key_a = entry.key.a;
            staged_info.key_b = entry.key.b;
            staged_info.key_c = entry.key.c;
            staged_info.key_d = entry.key.d;
            staged_info.version = entry.version;
            staged_info.has_friendly_name = entry.has_friendly_name ? 1U : 0U;
            std::string registered_name;
            if (const std::optional<libuasset::RegisteredCustomVersion> registered =
                    libuasset::find_registered_custom_version(entry.key)) {
                staged_info.is_registered = 1U;
                registered_name = registered->name;
            }
            const std::string formatted_key = entry.key.to_string();
            const std::string friendly_name =
                entry.has_friendly_name ? entry.friendly_name.to_utf8() : std::string();
            const uasset_status strings_status =
                make_uasset_strings({{&formatted_key, out_key},
                                 {&friendly_name, out_friendly_name},
                                 {&registered_name, out_registered_name}},
                                error);
            if (strings_status != UASSET_OK) {
                return strings_status;
            }
            *out_info = staged_info;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_chunk_id(uasset_package* package, uint32_t index, int32_t* out_chunk_id,
                                  uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected chunk ID read failure", [&]() -> uasset_status {
            if (package == nullptr || out_chunk_id == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointer must be non-NULL");
            }
            if (index >= package->package.summary.chunk_ids.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Chunk ID index is out of range");
            }
            *out_chunk_id = package->package.summary.chunk_ids[index];
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_additional_package(uasset_package* package, uint32_t index,
                                            uasset_string* out_name, uasset_error* error) {
    return guard_c_api_operation(
        error, "metadata", "Unexpected additional package read failure", [&]() -> uasset_status {
            if (package == nullptr || out_name == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            const std::vector<libuasset::FString>& packages =
                package->package.summary.additional_packages_to_cook;
            if (index >= packages.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Additional package index is out of range");
            }
            return make_uasset_string(packages[index].to_utf8(), out_name, error);
        });
}

} // extern "C"
