// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/summary_metadata.h>

#include <cstdint>
#include <cstring>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "format/saved_hash.h"
#include "package/package.h"
#include "package/package_summary.h"

namespace {

/** Error section for summary metadata accessor failures. */
constexpr const char* GSection = "summary-metadata";

} // namespace

uasset_status uasset_package_get_summary_metadata(const uasset_package* package,
                                                  uasset_package_summary_metadata* out_metadata,
                                                  uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected summary metadata read failure", [&]() -> uasset_status {
            if (package == nullptr || out_metadata == nullptr) {
                return libuasset::c_api_detail::set_bounded_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package and summary metadata output must be non-NULL");
            }
            const libuasset::PackageSummary& summary = package->package.summary;
            uasset_package_summary_metadata result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.saved_hash_offset = summary.has_saved_hash ? summary.saved_hash_offset : 0U;
            result.name_count = summary.name_count;
            result.name_offset = summary.name_offset;
            result.soft_object_paths_count = summary.soft_object_paths_count;
            result.soft_object_paths_offset = summary.soft_object_paths_offset;
            result.gatherable_text_data_count = summary.gatherable_text_data_count;
            result.gatherable_text_data_offset = summary.gatherable_text_data_offset;
            result.export_count = summary.export_count;
            result.export_offset = summary.export_offset;
            result.import_count = summary.import_count;
            result.import_offset = summary.import_offset;
            result.metadata_offset = summary.metadata_offset;
            result.depends_offset = summary.depends_offset;
            result.soft_package_references_count = summary.soft_package_references_count;
            result.soft_package_references_offset = summary.soft_package_references_offset;
            result.searchable_names_offset = summary.searchable_names_offset;
            result.thumbnail_table_offset = summary.thumbnail_table_offset;
            result.import_type_hierarchies_count = summary.import_type_hierarchies_count;
            result.import_type_hierarchies_offset = summary.import_type_hierarchies_offset;
            result.generation_count = summary.generation_count;
            result.asset_registry_data_offset = summary.asset_registry_data_offset;
            result.world_tile_info_data_offset = summary.world_tile_info_data_offset;
            result.preload_dependency_offset = summary.preload_dependency_offset;
            result.has_localization_id =
                (!summary.is_filter_editor_only() &&
                 summary.versions.ue4_at_least(libuasset::ue4_version::kLocalizationId))
                    ? 1U
                    : 0U;
            result.total_header_size = summary.total_header_size;
            result.bulk_data_start_offset = summary.bulk_data_start_offset;
            result.payload_toc_offset = summary.payload_toc_offset;
            result.data_resource_offset = summary.data_resource_offset;
            *out_metadata = result;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_info(uasset_package* package, uasset_package_info* out_info,
                                      uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, "package", "Unexpected package info query failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return libuasset::c_api_detail::make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    libuasset::ErrorCategory::invalid_argument,
                    "Package and output info must be non-NULL");
            }
            std::memset(out_info, 0, sizeof(*out_info));
            const libuasset::Package& p = package->package;
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(uasset_package_info));
            out_info->package_flags = p.summary.package_flags;
            out_info->effective_package_flags = p.summary.effective_package_flags();
            out_info->legacy_file_version = p.summary.versions.legacy_file_version;
            out_info->legacy_ue3_version = p.summary.versions.legacy_ue3_version;
            out_info->file_version_ue4 = p.summary.versions.ue4;
            out_info->file_version_ue5 = p.summary.versions.ue5;
            out_info->file_version_licensee = p.summary.versions.licensee;
            out_info->custom_version_count =
                static_cast<std::uint32_t>(p.summary.custom_versions.size());
            out_info->name_count = static_cast<std::uint32_t>(p.names.entries().size());
            out_info->import_count = static_cast<std::uint32_t>(p.imports.entries().size());
            out_info->export_count = static_cast<std::uint32_t>(p.exports.entries().size());
            out_info->depends_export_count =
                static_cast<std::uint32_t>(p.depends_map.export_dependencies.size());
            out_info->soft_package_reference_count =
                static_cast<std::uint32_t>(p.soft_package_references.references.size());
            out_info->soft_object_path_count =
                static_cast<std::uint32_t>(p.soft_object_paths.entries.size());
            out_info->total_header_size = p.summary.total_header_size;
            out_info->bulk_data_start_offset = p.summary.bulk_data_start_offset;
            out_info->payload_toc_offset = p.summary.payload_toc_offset;
            out_info->data_resource_offset = p.summary.data_resource_offset;
            out_info->has_saved_hash = p.summary.has_saved_hash ? 1U : 0U;
            out_info->saved_hash_verified = p.saved_hash_verified ? 1U : 0U;
            std::memcpy(out_info->saved_hash, p.summary.saved_hash.data(),
                        libuasset::kSavedHashSize);
            out_info->has_trailer = p.has_trailer ? 1U : 0U;
            out_info->byte_swapped = p.byte_swapped ? 1U : 0U;
            out_info->diagnostic_count = static_cast<std::uint32_t>(p.diagnostics.items().size());
            return UASSET_OK;
        });
}

uasset_status uasset_package_set_package_flags(uasset_package* package, uint32_t flags,
                                               uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, "package-mutations", "Unexpected package flag mutation failure",
        [&]() -> uasset_status {
            if (package == nullptr) {
                return libuasset::c_api_detail::make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    libuasset::ErrorCategory::invalid_argument, "Package must be non-NULL");
            }
            const libuasset::Status status = package->package.set_package_flags(flags);
            if (!status) {
                libuasset::c_api_detail::set_error(error, status.error());
                return libuasset::c_api_detail::status_from_category(status.error().category);
            }
            return UASSET_OK;
        });
}
