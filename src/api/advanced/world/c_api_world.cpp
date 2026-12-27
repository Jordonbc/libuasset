// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world.h>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/world_native_decode.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "world";

} // namespace

uasset_status uasset_package_decode_world_prefix(uasset_package* package, uint32_t export_index,
                                                 uasset_world_prefix_info* out_info,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Package and output are required",
                                                             GSection);
            }
            const libuasset::Status world =
                libuasset::require_world_export(package->package, export_index);
            if (!world) {
                return set_error(error, world.error());
            }
            const libuasset::ValueResult<libuasset::WorldPrefixDecode> decoded =
                libuasset::decode_world_prefix(package->package, export_index);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_world_prefix_info result{};
            result.struct_size = sizeof(result);
            result.persistent_level = decoded->persistent_level;
            result.has_persistent_level = 1U;
            result.script_start_offset = 4U;
            result.script_end_offset = decoded->script_end_offset;
            *out_info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected world prefix decode failure");
}
