#include <libuasset/advanced/world/world_semantics.h>

#include <cstdint>
#include <cstring>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include <libuasset/advanced/world/world_levels.h>

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::OwnedLuString;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-semantics";
constexpr const char* GLevelClassPath = "/Script/Engine.Level";
constexpr const char* GWorldSettingsClassPath = "/Script/Engine.WorldSettings";

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Resolves the export class path and requires one exact supported class. */
lu_status require_export_class(const lu_package* package, std::uint32_t export_index,
                               const char* expected_path, lu_error* error) {
    lu_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    lu_status status =
        lu_package_get_export(const_cast<lu_package*>(package), export_index, &entry, error);
    if (status != LU_OK)
        return status;
    OwnedLuString resolved;
    status = lu_package_resolve_reference(const_cast<lu_package*>(package), entry.class_index,
                                          resolved.out(), error);
    if (status != LU_OK)
        return status;
    const lu_string& resolved_value = resolved.value();
    const char* text = resolved_value.data != nullptr ? resolved_value.data : "";
    std::uint8_t equal = 0U;
    status = lu_object_paths_equal(text, expected_path, &equal, error);
    if (status != LU_OK)
        return status;
    if (equal == 0U)
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Export class is not the supported world class");
    return LU_OK;
}

} // namespace

lu_status lu_package_classify_world_partition(const lu_package* package,
                                              std::uint32_t level_export_index,
                                              lu_world_partition_status* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            lu_status status =
                require_export_class(package, level_export_index, GLevelClassPath, error);
            if (status != LU_OK)
                return status;
            std::uint8_t has_settings = 0U;
            std::int32_t settings_ref = 0;
            std::uint8_t is_local_settings = 0U;
            std::uint32_t settings_export = 0U;
            std::uint8_t has_partition = 0U;
            std::int32_t partition_ref = 0;
            status = lu_package_discover_world_partition(
                package, level_export_index, &has_settings, &settings_ref, &is_local_settings,
                &settings_export, &has_partition, &partition_ref, error);
            if (status != LU_OK)
                return status;
            if (is_local_settings != 0U) {
                status =
                    require_export_class(package, settings_export, GWorldSettingsClassPath, error);
                if (status != LU_OK)
                    return status;
            }

            lu_world_partition_status result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.has_world_settings = has_settings;
            result.world_settings_ref = settings_ref;
            result.world_settings_is_local = is_local_settings;
            result.world_settings_export_index = is_local_settings != 0U ? settings_export : 0U;
            result.has_world_partition_property = has_partition;
            result.world_partition_ref = partition_ref;
            result.world_partition_reference_kind = LU_REFERENCE_NULL;
            if (has_partition != 0U) {
                lu_reference_kind kind = LU_REFERENCE_INVALID;
                std::int32_t resolved_index = -1;
                status = lu_package_classify_reference(
                    const_cast<lu_package*>(package), partition_ref, &kind, &resolved_index, error);
                if (status != LU_OK)
                    return status;
                if (kind == LU_REFERENCE_INVALID)
                    return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                                "WorldPartition package index is outside the package tables");
                result.world_partition_reference_kind = static_cast<std::uint32_t>(kind);
                if (kind == LU_REFERENCE_EXPORT) {
                    result.world_partition_is_local = 1U;
                    result.world_partition_export_index =
                        static_cast<std::uint32_t>(resolved_index);
                    result.is_partitioned = 1U;
                } else if (kind == LU_REFERENCE_IMPORT) {
                    result.is_partitioned = 1U;
                }
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected world partition classification failure");
}
