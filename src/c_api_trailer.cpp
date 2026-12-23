#include "libuasset/libuasset_trailer.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "c_api_error_guard.h"
#include "c_api_internal.h"

namespace {

/** Error section for trailer payload accessor failures. */
constexpr const char* GSection = "trailer-payload";

constexpr std::size_t kCompressedHeaderSize = 64U;
constexpr std::size_t kMethodOffset = 8U;
constexpr std::size_t kRawSizeOffset = 16U;
constexpr std::size_t kStoredSizeOffset = 24U;
constexpr std::uint8_t kMethodNone = 0U;

// These fields are big-endian even in a little-endian UE package.
std::uint64_t read_header_u64(const std::uint8_t* at) noexcept {
    std::uint64_t result = 0U;
    for (std::size_t i = 0; i < sizeof(result); ++i) {
        result = (result << 8U) | at[i];
    }
    return result;
}

/** Reports a fixed view error without allocating across the C boundary. */
lu_status trailer_view_error(lu_error* error, libuasset::ErrorCategory category,
                             std::string_view message) {
    const lu_status status = libuasset::c_api_detail::status_from_category(category);
    return libuasset::c_api_detail::set_bounded_error(error, status, message, "trailer-payload");
}

} // namespace

lu_status lu_package_get_trailer_local_payload(const lu_package* package, uint32_t index,
                                               const uint8_t** out_data, size_t* out_size,
                                               lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected local trailer payload read failure", [&]() -> lu_status {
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
                return trailer_view_error(
                    error, ErrorCategory::invalid_argument,
                    "Trailer entry index is out of range or trailer is absent");
            }
            const libuasset::TrailerLookupEntry& entry = trailer.entries[index];
            if (!entry.is_local()) {
                return trailer_view_error(error, ErrorCategory::unsupported_operation,
                                          "Trailer entry has no local payload in this package");
            }
            const std::span<const uint8_t> payload =
                trailer.local_payload_view(source.original_bytes, entry);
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
        });
}

lu_status lu_package_validate_trailer_local_uncompressed_header(const lu_package* package,
                                                                std::uint32_t index,
                                                                lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected local trailer header validation failure", [&]() -> lu_status {
            const std::uint8_t* data = nullptr;
            std::size_t size = 0U;
            const lu_status status =
                lu_package_get_trailer_local_payload(package, index, &data, &size, error);
            if (status != LU_OK) {
                return status;
            }
            using libuasset::ErrorCategory;
            if (size < kCompressedHeaderSize) {
                return trailer_view_error(
                    error, ErrorCategory::malformed_structure,
                    "Local trailer buffer is smaller than its 64-byte header");
            }
            if (data[kMethodOffset] != kMethodNone) {
                return trailer_view_error(error, ErrorCategory::unsupported_operation,
                                          "Only method-None trailer payload headers are supported");
            }
            const libuasset::TrailerLookupEntry& entry = package->package.trailer.entries[index];
            const std::uint64_t raw = read_header_u64(data + kRawSizeOffset);
            if (read_header_u64(data + kStoredSizeOffset) != size ||
                entry.compressed_size != size) {
                return trailer_view_error(
                    error, ErrorCategory::malformed_structure,
                    "Trailer header stored size disagrees with its local buffer");
            }
            if (raw != entry.raw_size) {
                return trailer_view_error(
                    error, ErrorCategory::malformed_structure,
                    "Trailer header raw size disagrees with the lookup entry");
            }
            if (raw != size - kCompressedHeaderSize) {
                return trailer_view_error(error, ErrorCategory::malformed_structure,
                                          "Uncompressed trailer size does not match its raw bytes");
            }
            return LU_OK;
        });
}
