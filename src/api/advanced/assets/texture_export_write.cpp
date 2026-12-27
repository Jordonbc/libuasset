// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/texture_readers.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "api/advanced/assets/c_api_asset_payload_write_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/texture_native.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "texture-export-write";

uasset_status invalid(uasset_error* error, const char* message) {
    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, GSection);
}

} // namespace

uasset_status uasset_package_encode_texture_export_payload(
    const uasset_package* package, const uasset_texture_export_write_desc* desc,
    std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return invalid(error, "Package, texture description and outputs are required");
            }
            if (desc->struct_size != sizeof(uasset_texture_export_write_desc) ||
                desc->is_texture2d > 1U || desc->exposed_to_cooked_path > 1U ||
                desc->is_class_default_object > 1U || desc->has_lazy_guid > 1U ||
                desc->reserved[0] != 0U || desc->reserved[1] != 0U) {
                return invalid(error, "Invalid texture payload descriptor size, flags or padding");
            }
            if (desc->exposed_to_cooked_path != 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_COOKED,
                                    "Cooked texture path is outside uncooked serialization scope",
                                    GSection);
            }
            if (desc->opaque_tail_size != 0U && desc->opaque_tail == nullptr) {
                return invalid(error, "Texture opaque tail bytes are missing");
            }
            const uasset_status marker = validate_lazy_marker_fields(
                desc->is_class_default_object, desc->has_lazy_guid, desc->lazy_guid_words, error);
            if (marker != UASSET_OK)
                return marker;
            const std::span<const std::uint8_t> opaque_tail =
                desc->opaque_tail_size != 0U
                    ? std::span<const std::uint8_t>(desc->opaque_tail, desc->opaque_tail_size)
                    : std::span<const std::uint8_t>{};
            ValueResult<std::vector<std::uint8_t>> tail = encode_texture_export_native_tail(
                package->package.byte_swapped, desc->is_texture2d != 0U, desc->global_strip_flags,
                desc->class_strip_flags, opaque_tail);
            if (!tail) {
                return set_error(error, tail.error());
            }
            const bool include_marker = desc->is_class_default_object == 0U;
            return compose_asset_object_payload(package, desc->stream, include_marker,
                                                desc->has_lazy_guid != 0U, desc->lazy_guid_words,
                                                nullptr, 0U, tail->data(), tail->size(), out_data,
                                                out_size, error);
        },
        GSection, "Unexpected texture export payload encode error");
}
