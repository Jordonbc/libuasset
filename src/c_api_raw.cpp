#include "libuasset/libuasset_raw.h"

#include <cstdint>

#include "c_api_error_guard.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"

lu_status lu_package_get_original_bytes(const lu_package* package, const uint8_t** out_data,
                                        size_t* out_size, lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, "raw-package", "Unexpected raw package query failure", [&]() -> lu_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return libuasset::c_api_detail::tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT, "Package and output pointers are required",
                    "raw-package");
            }
            const libuasset::ByteStorage& bytes = package->package.original_bytes;
            *out_data = bytes.empty() ? nullptr : bytes.data();
            *out_size = bytes.size();
            return LU_OK;
        });
}
