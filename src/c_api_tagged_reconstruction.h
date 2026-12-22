#pragma once

#include <span>

#include "c_api_internal.h"

namespace libuasset::c_api_detail {

/** Typed FString entry point sharing the guarded tagged reconstruction implementation. */
lu_status resize_fstring_wire(lu_package& package, std::uint32_t export_index,
                              std::uint32_t ordinal, std::span<const std::uint8_t> wire,
                              lu_error* error);

} // namespace libuasset::c_api_detail
