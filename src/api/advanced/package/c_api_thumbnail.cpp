// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/thumbnail.h>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

namespace {

/** Public API section name for thumbnail payload diagnostics. */
constexpr const char* GSection = "thumbnails";

} // namespace

extern "C" uasset_status uasset_package_get_thumbnail_payload(const uasset_package* package,
                                                              uint32_t index,
                                                              const uint8_t** out_data,
                                                              size_t* out_size,
                                                              uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected thumbnail payload read failure", [&]() -> uasset_status {
            if (out_data != nullptr) {
                *out_data = nullptr;
            }
            if (out_size != nullptr) {
                *out_size = 0;
            }
            uasset_error_clear(error);
            const char* problem = nullptr;
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                problem = "Package and thumbnail payload outputs must be non-NULL";
            } else if (index >= package->package.thumbnails.entries.size()) {
                problem = "Thumbnail index is out of range";
            } else {
                const libuasset::ObjectThumbnail& thumbnail =
                    package->package.thumbnails.entries[index].thumbnail;
                if (!thumbnail.compressed_data.empty()) {
                    *out_data = thumbnail.compressed_data.data();
                    *out_size = thumbnail.compressed_data.size();
                }
                return UASSET_OK;
            }
            // Populate the fixed C diagnostic without allocating on an argument error.
            return libuasset::c_api_detail::set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                              problem, GSection);
        });
}
