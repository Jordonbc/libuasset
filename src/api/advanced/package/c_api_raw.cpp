// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/raw.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "package";

} // namespace

extern "C" {

uasset_status uasset_package_get_export_payload(uasset_package* package, uint32_t export_index,
                                                const uint8_t** out_data, size_t* out_size,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export payload query failure", [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            std::span<const std::uint8_t> payload;
            if (!package->package.get_export_payload(export_index, payload)) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Export index is out of range or payload unavailable");
            }
            *out_data = payload.data();
            *out_size = payload.size();
            return UASSET_OK;
        });
}

uasset_status uasset_package_set_export_payload(uasset_package* package, uint32_t export_index,
                                                const uint8_t* data, size_t size,
                                                int64_t script_start, int64_t script_end,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, "package-mutations", "Unexpected export payload mutation failure",
        [&]() -> uasset_status {
            if (package == nullptr || (data == nullptr && size != 0)) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package must be non-NULL and data must match size");
            }
            if (!supported_byte_count(size)) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Payload size exceeds supported bounds", GSection);
            }
            std::span<const std::uint8_t> bytes;
            if (size != 0) {
                bytes = std::span<const std::uint8_t>(data, size);
            }
            const libuasset::Status status =
                package->package.set_export_payload(export_index, bytes, script_start, script_end);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            return UASSET_OK;
        });
}

} // extern "C"
