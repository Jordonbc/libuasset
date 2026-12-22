#include "libuasset/libuasset_trailer.h"

#include <span>
#include <string_view>

#include "c_api_internal.h"

namespace {

/** Reports a fixed view error without allocating across the C boundary. */
lu_status trailer_view_error(lu_error* error, libuasset::ErrorCategory category,
                             std::string_view message) {
    using libuasset::c_api_detail::copy_c_string;
    const lu_status status = libuasset::c_api_detail::status_from_category(category);
    if (error != nullptr) {
        lu_error_clear(error);
        error->code = status;
        copy_c_string(error->category, sizeof(error->category),
                      libuasset::error_category_name(category));
        copy_c_string(error->message, sizeof(error->message), message);
        copy_c_string(error->section, sizeof(error->section), "trailer-payload");
    }
    return status;
}

} // namespace

lu_status lu_package_get_trailer_local_payload(const lu_package* package, uint32_t index,
                                              const uint8_t** out_data, size_t* out_size,
                                              lu_error* error) {
    if (out_data != nullptr) {
        *out_data = nullptr;
    }
    if (out_size != nullptr) {
        *out_size = 0U;
    }
    using libuasset::ErrorCategory;
    if (package == nullptr || out_data == nullptr || out_size == nullptr) {
        return trailer_view_error(error, ErrorCategory::invalid_argument,
                                  "Package and payload output pointers must be non-NULL");
    }
    const libuasset::Package& source = package->package;
    const libuasset::PackageTrailerInfo& trailer = source.trailer;
    if (!trailer.present || index >= trailer.entries.size()) {
        return trailer_view_error(error, ErrorCategory::invalid_argument,
                                  "Trailer entry index is out of range or trailer is absent");
    }
    const libuasset::TrailerLookupEntry& entry = trailer.entries[index];
    if (!entry.is_local()) {
        return trailer_view_error(error, ErrorCategory::unsupported_operation,
                                  "Trailer entry has no local payload in this package");
    }
    const std::span<const uint8_t> payload = trailer.local_payload_view(source.original_bytes, entry);
    if (payload.empty()) {
        return trailer_view_error(error, ErrorCategory::malformed_structure,
                                  "Local trailer payload range is invalid");
    }
    *out_data = payload.data();
    *out_size = payload.size();
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}
