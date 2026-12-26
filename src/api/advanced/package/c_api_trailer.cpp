#include <libuasset/advanced/package/trailer.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/blake3.h"
#include "format/compressed_buffer.h"
#include "package/package_writer_trailer.h"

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
uasset_status trailer_view_error(uasset_error* error, libuasset::ErrorCategory category,
                             std::string_view message) {
    const uasset_status status = libuasset::c_api_detail::status_from_category(category);
    return libuasset::c_api_detail::set_bounded_error(error, status, message, "trailer-payload");
}

} // namespace

namespace {

constexpr std::uint32_t kTrailerAccessLocal = 0U;
constexpr std::uint32_t kTrailerAccessReferenced = 1U;
constexpr std::uint32_t kTrailerAccessVirtualized = 2U;
constexpr std::uint16_t kTrailerKnownFilterMask = 0x001FU;
constexpr std::uint32_t kTrailerVersionOne = 1U;
constexpr std::uint32_t kTrailerVersionTwo = 2U;

/** Builds a bounded error status for authored trailer validation failures. */
uasset_status trailer_input_error(uasset_error* error, uasset_status status, libuasset::ErrorCategory category,
                              std::string_view message) {
    return libuasset::c_api_detail::make_error_status(error, status, category, std::string(message),
                                                      "trailer");
}

} // namespace

uasset_status uasset_package_set_trailer_payloads(uasset_package* package, int32_t version,
                                          const uasset_trailer_payload_input* payloads, uint32_t count,
                                          uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected authored trailer construction failure", [&]() -> uasset_status {
            using libuasset::ErrorCategory;
            if (package == nullptr || (payloads == nullptr && count != 0U)) {
                return trailer_input_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                           ErrorCategory::invalid_argument,
                                           "Package and trailer payload array are invalid");
            }
            if (version == 0) {
                return trailer_input_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION, ErrorCategory::unsupported_operation,
                    "Package trailer version 0 layout is unresolved; refusing construction");
            }
            if (version != static_cast<int32_t>(kTrailerVersionOne) &&
                version != static_cast<int32_t>(kTrailerVersionTwo)) {
                return trailer_input_error(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                                           ErrorCategory::unsupported_version,
                                           "Authored package trailer requires version 1 or 2");
            }
            if (count > package->package.limits.max_section_entries) {
                return trailer_input_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                           ErrorCategory::invalid_argument,
                                           "Authored trailer entry count exceeds limits");
            }
            std::vector<libuasset::TrailerPayloadStage> staged;
            staged.reserve(count);
            for (uint32_t index = 0U; index < count; ++index) {
                const uasset_trailer_payload_input& input = payloads[index];
                if (input.struct_size != sizeof(uasset_trailer_payload_input)) {
                    return trailer_input_error(
                        error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                        "Trailer payload input struct_size does not match the structure size");
                }
                if (input.reserved != 0U || input.flags != 0U ||
                    (input.filter_flags & static_cast<uint16_t>(~kTrailerKnownFilterMask)) != 0U ||
                    (version == static_cast<int32_t>(kTrailerVersionOne) &&
                     input.filter_flags != 0U)) {
                    return trailer_input_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                               ErrorCategory::invalid_argument,
                                               "Authored trailer entry metadata is invalid");
                }
                libuasset::TrailerPayloadStage entry;
                entry.flags = input.flags;
                entry.filter_flags = input.filter_flags;
                entry.access_mode = input.access_mode;
                if (input.access_mode == kTrailerAccessLocal) {
                    if (input.payload == nullptr && input.payload_size != 0U) {
                        return trailer_input_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                   ErrorCategory::invalid_argument,
                                                   "Local trailer payload pointer is NULL");
                    }
                    const std::span<const std::uint8_t> raw =
                        input.payload_size == 0U
                            ? std::span<const std::uint8_t>()
                            : std::span<const std::uint8_t>(input.payload, input.payload_size);
                    const std::array<std::uint8_t, 20> digest = libuasset::blake3_20(raw);
                    if (input.has_identifier != 0U &&
                        !std::equal(digest.begin(), digest.end(), input.identifier)) {
                        return trailer_input_error(
                            error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                            "Local trailer identifier does not match BLAKE3 raw payload digest");
                    }
                    entry.identifier = digest;
                    entry.offset_in_file = -1;
                    entry.raw_size = static_cast<std::uint64_t>(raw.size());
                    libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                        libuasset::encode_compressed_buffer_none(raw, 0U, 0U, 0U);
                    if (!encoded) {
                        return libuasset::c_api_detail::set_error(error, encoded.error());
                    }
                    entry.encoded_payload = std::move(*encoded);
                    entry.compressed_size =
                        static_cast<std::uint64_t>(entry.encoded_payload.size());
                } else if (input.access_mode == kTrailerAccessReferenced) {
                    if (input.has_identifier == 0U || input.offset_in_file < 0 ||
                        input.compressed_size == std::numeric_limits<std::uint64_t>::max()) {
                        return trailer_input_error(
                            error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                            "Referenced trailer payload metadata is invalid");
                    }
                    std::copy_n(input.identifier, entry.identifier.size(),
                                entry.identifier.begin());
                    entry.offset_in_file = input.offset_in_file;
                    entry.compressed_size = input.compressed_size;
                    entry.raw_size = input.raw_size;
                } else if (input.access_mode == kTrailerAccessVirtualized) {
                    if (input.has_identifier == 0U) {
                        return trailer_input_error(
                            error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                            "Virtualized trailer payload requires identifier");
                    }
                    std::copy_n(input.identifier, entry.identifier.size(),
                                entry.identifier.begin());
                    entry.offset_in_file = -1;
                    entry.compressed_size = std::numeric_limits<std::uint64_t>::max();
                    entry.raw_size = input.raw_size;
                } else {
                    return trailer_input_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                               ErrorCategory::invalid_argument,
                                               "Authored trailer access mode is invalid");
                }
                staged.push_back(std::move(entry));
            }
            libuasset::Package& target = package->package;
            target.trailer_override = true;
            target.authored_trailer_present = true;
            target.authored_trailer_version = version;
            target.authored_trailer_payloads = std::move(staged);
            target.modified = true;
            return UASSET_OK;
        });
}

uasset_status uasset_package_clear_trailer(uasset_package* package, uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected trailer removal failure", [&]() -> uasset_status {
            if (package == nullptr) {
                return trailer_input_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                           libuasset::ErrorCategory::invalid_argument,
                                           "Package must be non-NULL");
            }
            libuasset::Package& target = package->package;
            target.trailer_override = true;
            target.authored_trailer_present = false;
            target.authored_trailer_version = 2;
            target.authored_trailer_payloads.clear();
            target.modified = true;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_trailer_local_payload(const uasset_package* package, uint32_t index,
                                               const uint8_t** out_data, size_t* out_size,
                                               uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected local trailer payload read failure", [&]() -> uasset_status {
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
                uasset_error_clear(error);
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_validate_trailer_local_uncompressed_header(const uasset_package* package,
                                                                std::uint32_t index,
                                                                uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected local trailer header validation failure", [&]() -> uasset_status {
            const std::uint8_t* data = nullptr;
            std::size_t size = 0U;
            const uasset_status status =
                uasset_package_get_trailer_local_payload(package, index, &data, &size, error);
            if (status != UASSET_OK) {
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
            return UASSET_OK;
        });
}
