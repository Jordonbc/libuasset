// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/round_trip.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_package_options.h"
#include "core/error.h"
#include "package/package.h"
#include "package/package_writer.h"

namespace {

using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::status_from_category;

constexpr const char* GSection = "package-round-trip";
constexpr std::size_t GMinimumAllocationSize = 1U;

std::uint32_t to_public_level(libuasset::PreservationLevel level) noexcept {
    switch (level) {
    case libuasset::PreservationLevel::byte_identical:
        return UASSET_PRESERVATION_BYTE_IDENTICAL;
    case libuasset::PreservationLevel::structurally_preserving:
        return UASSET_PRESERVATION_STRUCTURALLY_PRESERVING;
    case libuasset::PreservationLevel::semantic:
        return UASSET_PRESERVATION_SEMANTIC;
    }
    return UASSET_PRESERVATION_SEMANTIC;
}

} // namespace

extern "C" {

uasset_status uasset_package_write_memory_with_level(uasset_package* package,
                                                     const uasset_write_options* options,
                                                     uasset_preservation_level* out_level,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package preservation write failure", [&]() -> uasset_status {
            if (package == nullptr || out_level == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         libuasset::ErrorCategory::invalid_argument,
                                         "Package, level and output pointers are required",
                                         GSection);
            }
            libuasset::WriteOptions write_options;
            const char* option_error = nullptr;
            if (!libuasset::c_api_detail::parse_write_options(options, write_options,
                                                              &option_error)) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         libuasset::ErrorCategory::invalid_argument,
                                         option_error != nullptr ? option_error
                                                                 : "Invalid uasset_write_options",
                                         GSection);
            }
            libuasset::ValueResult<libuasset::WriteResult> result =
                libuasset::serialize_package(package->package, write_options);
            if (!result) {
                set_error(error, result.error());
                return status_from_category(result.error().category);
            }
            const size_t size = result->bytes.size();
            uint8_t* buffer =
                static_cast<uint8_t*>(std::malloc(size == 0 ? GMinimumAllocationSize : size));
            if (buffer == nullptr) {
                return make_error_status(error, UASSET_ERROR_INTERNAL,
                                         libuasset::ErrorCategory::internal_error,
                                         "Failed to allocate output buffer", GSection);
            }
            if (size != 0) {
                std::memcpy(buffer, result->bytes.data(), size);
            }
            *out_data = buffer;
            *out_size = size;
            *out_level =
                static_cast<uasset_preservation_level>(to_public_level(result->preservation_level));
            return UASSET_OK;
        });
}

} // extern "C"
