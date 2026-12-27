// SPDX-License-Identifier: MPL-2.0

#include "api/advanced/assets/c_api_asset_payload_write_internal.h"

#include <array>
#include <memory>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_payload_write.h"
#include "objects/object_payload.h"

namespace {

using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::publish_uasset_bytes;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "asset-write";
constexpr const char* GObjectSection = "object-payload-write";
constexpr std::size_t GLazyGuidWordCount = 4U;

uasset_status invalid_argument(uasset_error* error, const char* message) {
    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, GSection);
}

} // namespace

uasset_status libuasset::c_api_detail::validate_lazy_marker_fields(
    std::uint8_t is_class_default_object, std::uint8_t has_lazy_guid,
    const std::uint32_t* lazy_guid_words, uasset_error* error) {
    if (is_class_default_object > 1U || has_lazy_guid > 1U) {
        return invalid_argument(error, "Asset payload flags must be 0 or 1");
    }
    const std::span<const std::uint32_t> words =
        lazy_guid_words == nullptr
            ? std::span<const std::uint32_t>{}
            : std::span<const std::uint32_t>(lazy_guid_words, GLazyGuidWordCount);
    const Status valid = libuasset::asset_write_detail::validate_lazy_marker_fields(
        is_class_default_object != 0U, has_lazy_guid != 0U, words);
    if (!valid) {
        return set_error(error, valid.error());
    }
    return UASSET_OK;
}

uasset_status libuasset::c_api_detail::compose_asset_object_payload(
    const uasset_package* package, const uasset_property_stream_desc* stream,
    bool include_lazy_marker, bool has_lazy_guid, const std::uint32_t lazy_guid_words[4],
    const std::uint8_t* prefix, std::size_t prefix_size, const std::uint8_t* tail,
    std::size_t tail_size, std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    if (package == nullptr || out_data == nullptr || out_size == nullptr) {
        return invalid_argument(error, "Package and output pointers are required");
    }
    const Status package_status =
        libuasset::asset_write_detail::require_versioned_editor_package(package->package);
    if (!package_status) {
        return set_error(error, package_status.error());
    }
    if (stream != nullptr && stream->struct_size != sizeof(uasset_property_stream_desc)) {
        return invalid_argument(error, "Invalid property stream descriptor size");
    }
    uasset_property_stream_desc local_stream{};
    if (stream == nullptr) {
        local_stream.struct_size = sizeof(local_stream);
    } else {
        local_stream = *stream;
    }
    local_stream.class_stream = 1U;
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((prefix_size > 0U && prefix == nullptr) || (tail_size > 0U && tail == nullptr)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Opaque prefix or tail bytes are missing", GObjectSection);
            }
            std::array<std::uint32_t, GLazyGuidWordCount> words{};
            if (lazy_guid_words != nullptr) {
                for (std::size_t index = 0U; index < GLazyGuidWordCount; ++index) {
                    words[index] = lazy_guid_words[index];
                }
            }
            const Status frame = libuasset::validate_object_payload_frame(
                true, include_lazy_marker, has_lazy_guid, words, prefix_size != 0U);
            if (!frame) {
                return set_error(error, frame.error());
            }
            const std::span<const std::uint8_t> prefix_bytes =
                prefix_size > 0U ? std::span<const std::uint8_t>(prefix, prefix_size)
                                 : std::span<const std::uint8_t>{};
            const std::span<const std::uint8_t> tail_bytes =
                tail_size > 0U ? std::span<const std::uint8_t>(tail, tail_size)
                               : std::span<const std::uint8_t>{};
            std::uint8_t* script_data = nullptr;
            std::size_t script_size = 0U;
            const uasset_status encoded = uasset_package_encode_property_stream(
                package, &local_stream, &script_data, &script_size, error);
            if (encoded != UASSET_OK) {
                return encoded;
            }
            const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> script_owner(
                script_data, uasset_buffer_release);
            const std::span<const std::uint8_t> script_bytes =
                script_data != nullptr && script_size > 0U
                    ? std::span<const std::uint8_t>(script_data, script_size)
                    : std::span<const std::uint8_t>{};
            const ValueResult<std::vector<std::uint8_t>> payload =
                libuasset::asset_write_detail::compose_asset_object_payload(
                    package->package, script_bytes, include_lazy_marker, has_lazy_guid, words,
                    prefix_bytes, tail_bytes);
            if (!payload) {
                return set_error(error, payload.error());
            }
            return publish_uasset_bytes(*payload, out_data, out_size,
                                        "Object payload allocation failed", GObjectSection, error);
        },
        GObjectSection, "Unexpected object payload compose failure");
}
