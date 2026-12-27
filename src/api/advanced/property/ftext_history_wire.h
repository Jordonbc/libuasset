// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <memory>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/ftext_history_internal.h"

namespace libuasset::c_api_detail::ftext_wire {

using FStringOwner = std::unique_ptr<uasset_fstring_value, decltype(&uasset_fstring_release)>;

/** Decode a previously validated field into its existing owned FString ABI. */
inline uasset_status own_field(bool swapped, std::span<const uint8_t> wire,
                               ftext_detail::StringPosition part, const ParseLimits& limits,
                               FStringOwner& out, uasset_error* error) {
    uasset_fstring_value* value = nullptr;
    const uasset_status status = decode_fstring_value_with_limits(
        swapped, wire.data() + part.offset, part.size, limits, &value, error);
    if (status == UASSET_OK)
        out.reset(value);
    return status;
}

/** Encode one public FString and replace its validated private field range. */
inline uasset_status replace_field(Package& package, uint32_t export_index,
                                   const ftext_detail::Field& field,
                                   ftext_detail::StringPosition part,
                                   const uasset_fstring_value* value, uasset_error* error,
                                   const char* section) {
    size_t width = 0;
    uint8_t* bytes = nullptr;
    const uasset_status encoded =
        uasset_fstring_encode(value, package.byte_swapped, &bytes, &width, error);
    if (encoded != UASSET_OK)
        return encoded;
    const std::unique_ptr<uint8_t, decltype(&uasset_buffer_release)> owner(bytes,
                                                                           uasset_buffer_release);
    const Status stored = ftext_detail::replace_field(
        package, export_index, field, part, std::span<const uint8_t>(bytes, width), section);
    return stored ? UASSET_OK : set_error(error, stored.error());
}

} // namespace libuasset::c_api_detail::ftext_wire
