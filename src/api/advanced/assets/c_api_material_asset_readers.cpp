// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/material_asset_readers.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <span>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_wire_codecs.h"
#include "assets/material_field_decode.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Error section for dedicated material and import-data readers. */
constexpr const char* kMaterialSection = "material-asset-readers";
/** Documented asset-import-data class path. */
constexpr const char* kAssetImportDataClassPath = "/Script/Engine.AssetImportData";
/** Documented base asset-user-data class path. */
constexpr const char* kAssetUserDataBaseClassPath = "/Script/Engine.AssetUserData";

/** Decodes the optional JSON FString while allowing a skipped text output. */
uasset_status decode_import_json(uint8_t swapped, const uint8_t* data, size_t size,
                                 uint8_t has_json_blob_gate, uasset_string* out_json,
                                 size_t* out_consumed, uasset_error* error) {
    const ValueResult<std::string> json = libuasset::asset_wire::decode_import_data_json(
        swapped != 0U, std::span<const std::uint8_t>(data, size),
        has_json_blob_gate != 0U, *out_consumed, kMaterialSection);
    if (!json) {
        return set_error(error, json.error());
    }
    if (out_json != nullptr) {
        const uasset_status status =
            libuasset::c_api_detail::make_uasset_string(*json, out_json, error);
        if (status != UASSET_OK) {
            return status;
        }
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_material_force_nanite_usage_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t has_nanite_force_usage_gate,
    uasset_material_force_nanite_usage_info* out, size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", kMaterialSection);
            }
            const ValueResult<libuasset::asset_wire::MaterialFieldBoolDecode> decoded =
                libuasset::asset_wire::decode_material_force_nanite_usage(
                    swapped != 0U, std::span<const std::uint8_t>(data, size),
                    has_nanite_force_usage_gate != 0U, kMaterialSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_material_force_nanite_usage_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.has_field = decoded->has_field ? 1U : 0U;
            result.force_nanite_usage = decoded->value ? 1U : 0U;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        kMaterialSection, "Unexpected bForceNaniteUsage decode failure");
}

uasset_status uasset_material_expression_legacy_color_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t has_legacy_color_input,
    uasset_material_expression_legacy_color_info* out, size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", kMaterialSection);
            }
            const ValueResult<libuasset::asset_wire::MaterialFieldWordDecode> decoded =
                libuasset::asset_wire::decode_material_expression_legacy_color(
                    swapped != 0U, std::span<const std::uint8_t>(data, size),
                    has_legacy_color_input != 0U, kMaterialSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_material_expression_legacy_color_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.has_color_constant = decoded->has_value ? 1U : 0U;
            result.color_word = decoded->value;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        kMaterialSection, "Unexpected legacy expression color decode failure");
}

uasset_status uasset_package_decode_material_shader_maps(
    const uasset_package* package, uint32_t export_index, uasset_byte_range* out_blocks,
    uint32_t capacity, uasset_material_shader_maps_inspection* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || (out_blocks == nullptr && capacity != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, output and block storage are required",
                                    kMaterialSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", kMaterialSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (classification.family != UASSET_ASSET_FAMILY_MATERIAL) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export is not a documented UMaterial", kMaterialSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", kMaterialSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status discovery = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            if (discovery != UASSET_OK) {
                return discovery;
            }
            uasset_tagged_property_list_release(list);
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Material native tail offset exceeds export payload",
                                    kMaterialSection);
            }
            const std::span<const std::uint8_t> tail =
                payload.subspan(static_cast<std::size_t>(frame.native_tail_offset));
            const ValueResult<libuasset::asset_wire::ShaderMapsDecodeResult> decoded =
                libuasset::asset_wire::decode_material_shader_maps(
                    source.byte_swapped, tail, libuasset::ParseLimits{}, kMaterialSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            if (out_blocks != nullptr && capacity != 0U) {
                const std::uint32_t written =
                    std::min(decoded->block_count, capacity);
                for (std::uint32_t index = 0U; index < written; ++index) {
                    out_blocks[index].offset =
                        frame.native_tail_offset + decoded->blocks[index].offset;
                    out_blocks[index].size = decoded->blocks[index].size;
                }
            }
            uasset_material_shader_maps_inspection result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.has_shader_map_blocks = 1U;
            result.block_count = decoded->block_count;
            result.native_tail_offset = frame.native_tail_offset;
            result.native_tail_size = static_cast<std::uint64_t>(tail.size());
            result.consumed_size = decoded->consumed;
            result.opaque_tail_offset = frame.native_tail_offset + decoded->consumed;
            result.opaque_tail_size =
                static_cast<std::uint64_t>(tail.size()) - decoded->consumed;
            *out = result;
            return UASSET_OK;
        },
        kMaterialSection, "Unexpected material shader-map inspection failure");
}

uasset_status uasset_asset_import_data_record_decode(uint8_t swapped, const uint8_t* data,
                                                     size_t size, uint8_t has_json_blob_gate,
                                                     uasset_asset_import_data_record_info* out,
                                                     uasset_string* out_json, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and output record are required", kMaterialSection);
            }
            size_t consumed = 0U;
            const uasset_status status = decode_import_json(swapped, data, size, has_json_blob_gate,
                                                            out_json, &consumed, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_asset_import_data_record_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.has_json_blob = has_json_blob_gate != 0U ? 1U : 0U;
            result.json_blob_offset = 0U;
            result.json_blob_wire_size = static_cast<std::uint64_t>(consumed);
            result.tagged_properties_offset = static_cast<std::uint64_t>(consumed);
            result.tagged_properties_size = static_cast<std::uint64_t>(size - consumed);
            result.has_tagged_properties_tail = result.tagged_properties_size != 0U ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        },
        kMaterialSection, "Unexpected asset import-data record decode failure");
}

uasset_status uasset_package_decode_asset_import_data_export(
    const uasset_package* package, uint32_t export_index, uint8_t has_json_blob_gate,
    uasset_package_asset_import_data_info* out, uasset_string* out_json, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", kMaterialSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", kMaterialSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (classification.family != UASSET_ASSET_FAMILY_ASSET_IMPORT_DATA ||
                *class_path != kAssetImportDataClassPath) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export is not a documented UAssetImportData",
                                    kMaterialSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", kMaterialSection);
            }
            uasset_asset_import_data_record_info record;
            std::memset(&record, 0, sizeof(record));
            const uasset_status record_status = uasset_asset_import_data_record_decode(
                source.byte_swapped ? 1U : 0U, payload.data(), payload.size(), has_json_blob_gate,
                &record, out_json, error);
            if (record_status != UASSET_OK) {
                return record_status;
            }
            uasset_package_asset_import_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.family = classification.family;
            result.has_json_blob = record.has_json_blob;
            result.has_tagged_properties_tail = record.has_tagged_properties_tail;
            result.payload_size = static_cast<std::uint64_t>(payload.size());
            result.json_blob_offset = record.json_blob_offset;
            result.json_blob_wire_size = record.json_blob_wire_size;
            result.tagged_properties_offset = record.tagged_properties_offset;
            result.tagged_properties_size = record.tagged_properties_size;
            *out = result;
            return UASSET_OK;
        },
        kMaterialSection, "Unexpected package asset import-data inspection failure");
}

uasset_status uasset_asset_user_data_classify(const char* class_path,
                                              uasset_asset_user_data_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (class_path == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Class path and output are required", kMaterialSection);
            }
            if (std::strcmp(class_path, kAssetUserDataBaseClassPath) != 0) {
                return make_error_status(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    libuasset::ErrorCategory::unsupported_operation,
                    "Only the documented UAssetUserData base class is statically identifiable; "
                    "subclasses require class-hierarchy resolution",
                    kMaterialSection);
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path, &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            uasset_asset_user_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.family = classification.family;
            result.is_documented_base_class = 1U;
            result.has_native_prefix = 0U;
            result.has_tagged_properties = 0U;
            result.uses_instanced_owner_reference = 1U;
            result.has_serialize_override = 0U;
            *out = result;
            return UASSET_OK;
        },
        kMaterialSection, "Unexpected asset user-data classification failure");
}
