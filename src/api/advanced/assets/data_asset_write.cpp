#include <libuasset/advanced/assets/data_asset.h>

#include <cstddef>
#include <cstdint>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_payload_write.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::asset_write_detail;

namespace {

constexpr const char* GSection = "data-asset-write";

} // namespace

lu_status lu_package_encode_data_asset_payload(const lu_package* package,
                                               const lu_data_asset_payload_desc* desc,
                                               uint8_t** out_data, size_t* out_size,
                                               lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, DataAsset description and outputs are required",
                                    GSection);
            }
            if (desc->struct_size != sizeof(lu_data_asset_payload_desc)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid DataAsset payload descriptor size", GSection);
            }
            const lu_status marker = validate_lazy_marker_fields(
                desc->is_class_default_object, desc->has_lazy_guid, desc->lazy_guid_words, error);
            if (marker != LU_OK) {
                return marker;
            }
            const bool include_marker = desc->is_class_default_object == 0U;
            return compose_asset_object_payload(
                package, desc->stream, include_marker, desc->has_lazy_guid != 0U,
                desc->lazy_guid_words, nullptr, 0U, nullptr, 0U, out_data, out_size, error);
        },
        GSection, "Unexpected DataAsset payload encode error");
}
