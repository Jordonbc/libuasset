// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/top_level_path.h>

#include "api/common/c_api_tagged_internal.h"
#include "property/top_level_asset_path_value.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::property_detail;

namespace {

constexpr const char* GSection = "top-level-asset-path-property";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

} // namespace

uasset_status uasset_package_get_top_level_asset_path_property(
    uasset_package* package, const uasset_tagged_stream_range* outer, uint32_t ordinal,
    uasset_top_level_path_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            const ValueResult<DecodedTopLevelAssetPath> decoded =
                read_top_level_asset_path_property(package->package, translate_tagged_range(*outer),
                                                   ordinal);
            if (!decoded)
                return set_error(error, decoded.error());
            uasset_top_level_path_value result{};
            result.present = decoded->present;
            result.package_name = {decoded->package_name.index, decoded->package_name.number};
            result.asset_name = {decoded->asset_name.index, decoded->asset_name.number};
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected tagged asset path read failure");
}
