#include <libuasset/advanced/package/summary_metadata.h>

#include <cstdint>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_summary.h"

namespace {

/** Error section for summary metadata accessor failures. */
constexpr const char* GSection = "summary-metadata";

} // namespace

lu_status lu_package_get_summary_metadata(const lu_package* package,
                                          lu_package_summary_metadata* out_metadata,
                                          lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected summary metadata read failure", [&]() -> lu_status {
            if (package == nullptr || out_metadata == nullptr) {
                return libuasset::c_api_detail::set_bounded_error(
                    error, LU_ERROR_INVALID_ARGUMENT,
                    "Package and summary metadata output must be non-NULL");
            }
            const libuasset::PackageSummary& summary = package->package.summary;
            lu_package_summary_metadata result{};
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
            return LU_OK;
        });
}
