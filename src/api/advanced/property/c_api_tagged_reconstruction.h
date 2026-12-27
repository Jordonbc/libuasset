// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <span>

#include "api/common/c_api_internal.h"
#include "property/tagged_stream_writer.h"

namespace libuasset::c_api_detail {

/** Stream-level tag edit operation. */
enum class TaggedStreamEditOperation : std::uint8_t {
    /** Replace an existing non-terminator property entry. */
    replace = 0U,
    /** Insert a property entry at an ordinal (including before None). */
    insert = 1U,
    /** Remove an existing non-terminator property entry. */
    remove = 2U,
};

/** Applies one stream-level tag edit under the exact ordinary UObject proof. */
uasset_status edit_tagged_stream_entry(uasset_package& package, std::uint32_t export_index,
                                       std::uint32_t ordinal, TaggedStreamEditOperation operation,
                                       const PropertyTagDescriptor* descriptor,
                                       std::span<const std::uint8_t> value, uasset_error* error);

/** Typed FString entry point sharing the guarded tagged reconstruction implementation. */
uasset_status resize_fstring_wire(uasset_package& package, std::uint32_t export_index,
                                  std::uint32_t ordinal, std::span<const std::uint8_t> wire,
                                  uasset_error* error);

} // namespace libuasset::c_api_detail
