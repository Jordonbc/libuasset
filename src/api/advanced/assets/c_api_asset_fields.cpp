#include <libuasset/advanced/assets/asset_types.h>

#include <cstring>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "asset-fields";

} // namespace

uasset_status uasset_material_instance_prefix_decode(uint8_t swapped, const uint8_t* data,
                                                     size_t size,
                                                     uint8_t has_saved_cached_data_gate,
                                                     uasset_material_instance_prefix_info* out,
                                                     size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            uasset_material_instance_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            if (has_saved_cached_data_gate != 0U) {
                libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                               swapped != 0U);
                bool saved = false;
                const libuasset::Status status = reader.read_bool32(saved);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "bSavedCachedData bool is truncated or invalid", GSection);
                }
                result.has_saved_cached_data = 1U;
                result.saved_cached_data = saved ? 1U : 0U;
                result.has_opaque_cached_data = saved ? 1U : 0U;
                result.opaque_tail_offset = reader.position();
                *out_consumed = static_cast<size_t>(reader.position());
            } else {
                result.opaque_tail_offset = 0U;
                *out_consumed = 0U;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected material instance prefix decode failure");
}

uasset_status uasset_package_find_asset_tagged_property(const uasset_package* package,
                                                        uint32_t export_index,
                                                        const char* property_name,
                                                        uint8_t* out_present, uint32_t* out_ordinal,
                                                        uasset_tagged_property_info* out_info,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || property_name == nullptr || property_name[0] == '\0' ||
                out_present == nullptr || out_ordinal == nullptr || out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, property name and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status discovery = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            if (discovery != UASSET_OK) {
                return discovery;
            }
            const std::uint32_t count = uasset_tagged_property_list_count(list);
            std::uint8_t found = 0U;
            for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
                uasset_tagged_property_info info;
                std::memset(&info, 0, sizeof(info));
                if (uasset_tagged_property_list_get(list, ordinal, &info, nullptr) != UASSET_OK) {
                    continue;
                }
                const ValueResult<std::string> resolved =
                    libuasset::resolve_name_ref(source, {info.name.index, info.name.number});
                if (resolved && *resolved == property_name) {
                    *out_ordinal = ordinal;
                    *out_info = info;
                    found = 1U;
                    break;
                }
            }
            uasset_tagged_property_list_release(list);
            *out_present = found;
            return UASSET_OK;
        },
        GSection, "Unexpected asset tagged property lookup failure");
}
