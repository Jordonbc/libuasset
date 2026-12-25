#include <libuasset/advanced/world/data_layers.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <set>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include <libuasset/advanced/world/level_fields.h>

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::OwnedLuString;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "data-layers";
constexpr const char* GWorldDataLayersClass = "/Script/Engine.WorldDataLayers";
constexpr std::int32_t GCvarUnloaded = 0;
constexpr std::int32_t GCvarLoaded = 1;
constexpr std::int32_t GCvarActivated = 2;

using WorldDataLayersOwner =
    std::unique_ptr<lu_world_data_layers_fields, decltype(&lu_world_data_layers_release)>;

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Resolves the export class path and compares it to the expected exact path. */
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
                    "Export class is not the supported data-layer class");
    return LU_OK;
}

/** Classifies one package reference and counts its kind into the report. */
lu_status classify_reference(const lu_package* package, std::int32_t reference,
                             lu_reference_kind& kind, lu_error* error) {
    std::int32_t resolved_index = -1;
    const lu_status status = lu_package_classify_reference(
        const_cast<lu_package*>(package), reference, &kind, &resolved_index, error);
    return status;
}

} // namespace

lu_status lu_data_layer_runtime_state_from_cvar(std::int32_t cvar_value, std::uint32_t* out_state,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_state == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Output state is required");
            std::uint32_t state = 0U;
            if (cvar_value == GCvarUnloaded)
                state = LU_DATA_LAYER_RUNTIME_UNLOADED;
            else if (cvar_value == GCvarLoaded)
                state = LU_DATA_LAYER_RUNTIME_LOADED;
            else if (cvar_value == GCvarActivated)
                state = LU_DATA_LAYER_RUNTIME_ACTIVATED;
            else
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Data-layer CVar value is outside the documented 0..2 range");
            *out_state = state;
            return LU_OK;
        },
        GSection, "Unexpected data-layer CVar state mapping failure");
}

lu_status lu_package_validate_world_data_layers_membership(const lu_package* package,
                                                           std::uint32_t export_index,
                                                           lu_world_data_layers_validation* out,
                                                           lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            lu_status status =
                require_export_class(package, export_index, GWorldDataLayersClass, error);
            if (status != LU_OK)
                return status;
            lu_world_data_layers_fields* raw_fields = nullptr;
            status = lu_package_decode_world_data_layers(package, export_index, &raw_fields, error);
            if (status != LU_OK)
                return status;
            const WorldDataLayersOwner fields(raw_fields, &lu_world_data_layers_release);
            lu_world_data_layers_info info;
            std::memset(&info, 0, sizeof(info));
            status = lu_world_data_layers_get_info(fields.get(), &info, error);
            if (status != LU_OK)
                return status;

            lu_world_data_layers_validation result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.has_data_layer_instances = info.has_data_layer_instances;
            result.has_root_external_data_layer = info.has_root_external_data_layer;
            result.instance_count = info.data_layer_instance_count;
            result.root_reference_kind = LU_REFERENCE_NULL;

            std::set<std::int32_t> unique_refs;
            for (std::uint32_t index = 0U; index < info.data_layer_instance_count; ++index) {
                std::int32_t reference = 0;
                status = lu_world_data_layers_get_data_layer_instance(fields.get(), index,
                                                                      &reference, error);
                if (status != LU_OK)
                    return status;
                lu_reference_kind kind = LU_REFERENCE_INVALID;
                status = classify_reference(package, reference, kind, error);
                if (status != LU_OK)
                    return status;
                if (kind == LU_REFERENCE_INVALID)
                    return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                                "DataLayerInstances reference is outside the package tables");
                if (kind == LU_REFERENCE_EXPORT)
                    ++result.export_instance_ref_count;
                else if (kind == LU_REFERENCE_IMPORT)
                    ++result.import_instance_ref_count;
                else if (kind == LU_REFERENCE_NULL)
                    ++result.null_instance_ref_count;
                if (!unique_refs.insert(reference).second) {
                    ++result.duplicate_instance_ref_count;
                    result.issue_flags |= LU_WORLD_DATA_LAYERS_ISSUE_DUPLICATE_INSTANCE_REF;
                }
            }
            result.unique_instance_count = static_cast<std::uint32_t>(unique_refs.size());

            if (info.has_root_external_data_layer) {
                result.root_external_data_layer_ref = info.root_external_data_layer_ref;
                lu_reference_kind root_kind = LU_REFERENCE_INVALID;
                status = classify_reference(package, info.root_external_data_layer_ref, root_kind,
                                            error);
                if (status != LU_OK)
                    return status;
                result.root_reference_kind = static_cast<std::uint32_t>(root_kind);
                if (root_kind == LU_REFERENCE_INVALID)
                    return fail(
                        error, LU_ERROR_MALFORMED_PROPERTY,
                        "RootExternalDataLayerInstance reference is outside the package tables");
                result.root_is_valid = 1U;
                result.root_is_null = root_kind == LU_REFERENCE_NULL ? 1U : 0U;
                result.root_in_instances =
                    unique_refs.find(info.root_external_data_layer_ref) != unique_refs.end() ? 1U
                                                                                             : 0U;
                if (result.root_is_null == 0U && result.root_in_instances == 0U)
                    result.issue_flags |= LU_WORLD_DATA_LAYERS_ISSUE_ROOT_NOT_IN_INSTANCES;
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected world data layers membership validation failure");
}
