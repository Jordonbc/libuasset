// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_asset.h>

#include <cstddef>
#include <cstdint>

#include "api/advanced/assets/c_api_asset_payload_write_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "data-asset-write";

} // namespace

uasset_status uasset_package_encode_data_asset_payload(const uasset_package* package,
                                                       const uasset_data_asset_payload_desc* desc,
                                                       uint8_t** out_data, size_t* out_size,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, DataAsset description and outputs are required",
                                    GSection);
            }
            if (desc->struct_size != sizeof(uasset_data_asset_payload_desc)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid DataAsset payload descriptor size", GSection);
            }
            const uasset_status marker = validate_lazy_marker_fields(
                desc->is_class_default_object, desc->has_lazy_guid, desc->lazy_guid_words, error);
            if (marker != UASSET_OK) {
                return marker;
            }
            const bool include_marker = desc->is_class_default_object == 0U;
            return compose_asset_object_payload(
                package, desc->stream, include_marker, desc->has_lazy_guid != 0U,
                desc->lazy_guid_words, nullptr, 0U, nullptr, 0U, out_data, out_size, error);
        },
        GSection, "Unexpected DataAsset payload encode error");
}
