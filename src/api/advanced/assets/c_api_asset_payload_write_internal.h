// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>

#include "package/package.h"
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/libuasset.h>

struct uasset_package;

namespace libuasset::c_api_detail {

/** Validates C lazy-marker descriptor fields and translates private errors. */
uasset_status validate_lazy_marker_fields(std::uint8_t is_class_default_object,
                                          std::uint8_t has_lazy_guid,
                                          const std::uint32_t* lazy_guid_words,
                                          uasset_error* error);

/** Validates C asset compose inputs, encodes the script and publishes the payload. */
uasset_status compose_asset_object_payload(
    const uasset_package* package, const uasset_property_stream_desc* stream,
    bool include_lazy_marker, bool has_lazy_guid, const std::uint32_t lazy_guid_words[4],
    const std::uint8_t* prefix, std::size_t prefix_size, const std::uint8_t* tail,
    std::size_t tail_size, std::uint8_t** out_data, std::size_t* out_size, uasset_error* error);

} // namespace libuasset::c_api_detail
