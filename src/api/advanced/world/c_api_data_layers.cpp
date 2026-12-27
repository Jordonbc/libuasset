// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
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
using libuasset::c_api_detail::OwnedUassetString;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "data-layers";
constexpr const char* GWorldDataLayersClass = "/Script/Engine.WorldDataLayers";
constexpr std::int32_t GCvarUnloaded = 0;
constexpr std::int32_t GCvarLoaded = 1;
constexpr std::int32_t GCvarActivated = 2;

using WorldDataLayersOwner =
    std::unique_ptr<uasset_world_data_layers_fields, decltype(&uasset_world_data_layers_release)>;

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Resolves the export class path and compares it to the expected exact path. */
uasset_status require_export_class(const uasset_package* package, std::uint32_t export_index,
                                   const char* expected_path, uasset_error* error) {
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    uasset_status status = uasset_package_get_export(const_cast<uasset_package*>(package),
                                                     export_index, &entry, error);
    if (status != UASSET_OK)
        return status;
    OwnedUassetString resolved;
    status = uasset_package_resolve_reference(const_cast<uasset_package*>(package),
                                              entry.class_index, resolved.out(), error);
    if (status != UASSET_OK)
        return status;
    const uasset_string& resolved_value = resolved.value();
    const char* text = resolved_value.data != nullptr ? resolved_value.data : "";
    std::uint8_t equal = 0U;
    status = uasset_object_paths_equal(text, expected_path, &equal, error);
    if (status != UASSET_OK)
        return status;
    if (equal == 0U)
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Export class is not the supported data-layer class");
    return UASSET_OK;
}

/** Classifies one package reference and counts its kind into the report. */
uasset_status classify_reference(const uasset_package* package, std::int32_t reference,
                                 uasset_reference_kind& kind, uasset_error* error) {
    std::int32_t resolved_index = -1;
    const uasset_status status = uasset_package_classify_reference(
        const_cast<uasset_package*>(package), reference, &kind, &resolved_index, error);
    return status;
}

} // namespace

uasset_status uasset_data_layer_runtime_state_from_cvar(std::int32_t cvar_value,
                                                        std::uint32_t* out_state,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_state == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Output state is required");
            std::uint32_t state = 0U;
            if (cvar_value == GCvarUnloaded)
                state = UASSET_DATA_LAYER_RUNTIME_UNLOADED;
            else if (cvar_value == GCvarLoaded)
                state = UASSET_DATA_LAYER_RUNTIME_LOADED;
            else if (cvar_value == GCvarActivated)
                state = UASSET_DATA_LAYER_RUNTIME_ACTIVATED;
            else
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Data-layer CVar value is outside the documented 0..2 range");
            *out_state = state;
            return UASSET_OK;
        },
        GSection, "Unexpected data-layer CVar state mapping failure");
}

uasset_status uasset_package_validate_world_data_layers_membership(
    const uasset_package* package, std::uint32_t export_index,
    uasset_world_data_layers_validation* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            uasset_status status =
                require_export_class(package, export_index, GWorldDataLayersClass, error);
            if (status != UASSET_OK)
                return status;
            uasset_world_data_layers_fields* raw_fields = nullptr;
            status =
                uasset_package_decode_world_data_layers(package, export_index, &raw_fields, error);
            if (status != UASSET_OK)
                return status;
            const WorldDataLayersOwner fields(raw_fields, &uasset_world_data_layers_release);
            uasset_world_data_layers_info info;
            std::memset(&info, 0, sizeof(info));
            status = uasset_world_data_layers_get_info(fields.get(), &info, error);
            if (status != UASSET_OK)
                return status;

            uasset_world_data_layers_validation result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.has_data_layer_instances = info.has_data_layer_instances;
            result.has_root_external_data_layer = info.has_root_external_data_layer;
            result.instance_count = info.data_layer_instance_count;
            result.root_reference_kind = UASSET_REFERENCE_NULL;

            std::set<std::int32_t> unique_refs;
            for (std::uint32_t index = 0U; index < info.data_layer_instance_count; ++index) {
                std::int32_t reference = 0;
                status = uasset_world_data_layers_get_data_layer_instance(fields.get(), index,
                                                                          &reference, error);
                if (status != UASSET_OK)
                    return status;
                uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
                status = classify_reference(package, reference, kind, error);
                if (status != UASSET_OK)
                    return status;
                if (kind == UASSET_REFERENCE_INVALID)
                    return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "DataLayerInstances reference is outside the package tables");
                if (kind == UASSET_REFERENCE_EXPORT)
                    ++result.export_instance_ref_count;
                else if (kind == UASSET_REFERENCE_IMPORT)
                    ++result.import_instance_ref_count;
                else if (kind == UASSET_REFERENCE_NULL)
                    ++result.null_instance_ref_count;
                if (!unique_refs.insert(reference).second) {
                    ++result.duplicate_instance_ref_count;
                    result.issue_flags |= UASSET_WORLD_DATA_LAYERS_ISSUE_DUPLICATE_INSTANCE_REF;
                }
            }
            result.unique_instance_count = static_cast<std::uint32_t>(unique_refs.size());

            if (info.has_root_external_data_layer) {
                result.root_external_data_layer_ref = info.root_external_data_layer_ref;
                uasset_reference_kind root_kind = UASSET_REFERENCE_INVALID;
                status = classify_reference(package, info.root_external_data_layer_ref, root_kind,
                                            error);
                if (status != UASSET_OK)
                    return status;
                result.root_reference_kind = static_cast<std::uint32_t>(root_kind);
                if (root_kind == UASSET_REFERENCE_INVALID)
                    return fail(
                        error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "RootExternalDataLayerInstance reference is outside the package tables");
                result.root_is_valid = 1U;
                result.root_is_null = root_kind == UASSET_REFERENCE_NULL ? 1U : 0U;
                result.root_in_instances =
                    unique_refs.find(info.root_external_data_layer_ref) != unique_refs.end() ? 1U
                                                                                             : 0U;
                if (result.root_is_null == 0U && result.root_in_instances == 0U)
                    result.issue_flags |= UASSET_WORLD_DATA_LAYERS_ISSUE_ROOT_NOT_IN_INSTANCES;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected world data layers membership validation failure");
}
