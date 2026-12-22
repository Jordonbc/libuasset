#include "libuasset/libuasset_world_partition_validation.h"

#include <cstdint>
#include <cstring>
#include <string>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_metadata.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "ofpa-validation";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr const char* GWorldPartitionClassPath = "/Script/Engine.WorldPartition";

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** True when an export resolves to the exact expected class path. */
lu_status export_matches_class(lu_package* package, std::uint32_t export_index,
                               const char* expected_path, bool& matches, lu_error* error) {
    matches = false;
    lu_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    lu_status status = lu_package_get_export(package, export_index, &entry, error);
    if (status != LU_OK)
        return status;
    lu_string class_path = {nullptr, 0U};
    status = lu_package_resolve_reference(package, entry.class_index, &class_path, error);
    if (status != LU_OK)
        return status;
    const char* text = class_path.data != nullptr ? class_path.data : "";
    std::uint8_t equal = 0U;
    status = lu_object_paths_equal(text, expected_path, &equal, error);
    lu_string_release(&class_path);
    if (status != LU_OK)
        return status;
    matches = equal != 0U;
    return LU_OK;
}

} // namespace

lu_status lu_package_validate_ofpa_package_metadata(
    const lu_package* package, const lu_world_partition_versions* versions,
    lu_ofpa_package_validation* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            if (versions != nullptr && versions->struct_size != 0U &&
                versions->struct_size < sizeof(lu_world_partition_versions))
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Versions struct_size is too small");

            lu_package_info info;
            std::memset(&info, 0, sizeof(info));
            lu_status status = lu_package_get_info(const_cast<lu_package*>(package), &info,
                                                   error);
            if (status != LU_OK)
                return status;
            lu_package_details details;
            std::memset(&details, 0, sizeof(details));
            status = lu_package_get_details(const_cast<lu_package*>(package), &details, error);
            if (status != LU_OK)
                return status;

            lu_ofpa_package_validation result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.export_count = info.export_count;
            result.contains_map = details.contains_map;
            result.contains_map_data = details.contains_map_data;
            result.has_world_tile = details.has_world_tile;
            result.external_package_existence_unverified = 1U;

            for (std::uint32_t export_index = 0U; export_index < info.export_count;
                 ++export_index) {
                bool is_world = false;
                status = export_matches_class(const_cast<lu_package*>(package), export_index,
                                              GWorldClassPath, is_world, error);
                if (status != LU_OK)
                    return status;
                if (is_world)
                    ++result.world_export_count;
                bool is_world_partition = false;
                status = export_matches_class(const_cast<lu_package*>(package), export_index,
                                              GWorldPartitionClassPath, is_world_partition,
                                              error);
                if (status != LU_OK)
                    return status;
                if (is_world_partition)
                    ++result.world_partition_export_count;
            }
            result.has_world_export = result.world_export_count != 0U ? 1U : 0U;
            result.has_world_partition_export =
                result.world_partition_export_count != 0U ? 1U : 0U;

            lu_string package_name = {nullptr, 0U};
            status = lu_package_get_package_name(const_cast<lu_package*>(package), &package_name,
                                                 error);
            if (status != LU_OK)
                return status;
            std::string package_path;
            if (package_name.data != nullptr)
                package_path.assign(package_name.data, package_name.length);
            lu_string_release(&package_name);

            lu_string prefix = {nullptr, 0U};
            lu_string base_filename = {nullptr, 0U};
            const lu_status classify_status = lu_ofpa_classify_package_path(
                package_path.c_str(), &result.package_path_kind, &result.package_path_scheme,
                &result.package_path_has_scheme, &prefix, &base_filename, error);
            if (classify_status == LU_OK) {
                result.package_path_is_ofpa = 1U;
            } else if (classify_status == LU_ERROR_INVALID_ARGUMENT) {
                /* Ordinary non-OFPA package paths are not an error. */
                result.package_path_kind = LU_OFPA_PACKAGE_NONE;
                result.package_path_scheme = 0U;
                result.package_path_has_scheme = 0U;
                if (error != nullptr)
                    lu_error_clear(error);
            } else if (classify_status == LU_ERROR_MALFORMED_STRUCTURE) {
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH;
                if (error != nullptr)
                    lu_error_clear(error);
            } else {
                lu_string_release(&prefix);
                lu_string_release(&base_filename);
                return classify_status;
            }
            lu_string_release(&prefix);
            lu_string_release(&base_filename);

            lu_string class_path = {nullptr, 0U};
            lu_actor_metadata* metadata = nullptr;
            std::uint8_t metadata_found = 0U;
            std::uint32_t metadata_object_index = 0U;
            status = lu_package_find_actor_registry_metadata(
                package, &metadata_found, &metadata_object_index, &class_path, &metadata, error);
            if (status != LU_OK) {
                lu_string_release(&class_path);
                lu_actor_metadata_release(metadata);
                return status;
            }
            if (metadata_found != 0U) {
                result.has_actor_registry_metadata = 1U;
                result.actor_registry_object_index = metadata_object_index;
                lu_actor_registry_metadata_validation validation;
                std::memset(&validation, 0, sizeof(validation));
                status = lu_package_validate_actor_registry_metadata(
                    package, metadata_object_index, versions, &validation, error);
                if (status != LU_OK) {
                    lu_string_release(&class_path);
                    lu_actor_metadata_release(metadata);
                    return status;
                }
                result.actor_metadata_version_count = validation.version_count;
                result.actor_metadata_known_version_count = validation.known_version_count;
                result.actor_metadata_unknown_version_count = validation.unknown_version_count;
                result.actor_metadata_historical_gate_count = validation.historical_gate_count;
                result.descriptor_size = validation.descriptor_size;
                result.actor_registry_opaque_required = validation.opaque_required;
                result.actor_registry_consistency_checked = validation.consistency_checked;
                result.actor_registry_class_matches_base =
                    validation.class_path_matches_base_class;
                result.actor_registry_class_matches_native =
                    validation.class_path_matches_native_class;
                result.actor_registry_has_class_fields = validation.has_descriptor_class_fields;
            }
            lu_string_release(&class_path);
            lu_actor_metadata_release(metadata);

            if (result.contains_map != 0U && result.world_export_count == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_MAP_FLAG_WITHOUT_WORLD_EXPORT;
            if (result.world_export_count != 0U && result.contains_map == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_WORLD_EXPORT_WITHOUT_MAP_FLAG;
            if (result.has_world_tile != 0U && result.contains_map == 0U &&
                result.contains_map_data == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_WORLD_TILE_WITHOUT_MAP_FLAG;
            if (result.world_partition_export_count != 0U && result.contains_map == 0U)
                result.issue_flags |=
                    LU_OFPA_VALIDATION_ISSUE_WORLD_PARTITION_WITHOUT_MAP_FLAG;
            if (result.has_actor_registry_metadata != 0U && result.package_path_is_ofpa == 0U)
                result.issue_flags |=
                    LU_OFPA_VALIDATION_ISSUE_ACTOR_REGISTRY_NOT_ON_OFPA_PACKAGE;
            const bool ofpa_actor_kind =
                result.package_path_is_ofpa != 0U &&
                result.package_path_kind != LU_OFPA_PACKAGE_EXTERNAL_OBJECTS;
            if (ofpa_actor_kind && result.has_actor_registry_metadata == 0U)
                result.issue_flags |=
                    LU_OFPA_VALIDATION_ISSUE_OFPA_PACKAGE_WITHOUT_ACTOR_REGISTRY;
            if (result.actor_registry_consistency_checked != 0U &&
                result.actor_registry_has_class_fields != 0U &&
                result.actor_registry_class_matches_base == 0U &&
                result.actor_registry_class_matches_native == 0U)
                result.issue_flags |= LU_OFPA_VALIDATION_ISSUE_ACTOR_CLASS_PATH_MISMATCH;

            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected OFPA package metadata validation failure");
}
