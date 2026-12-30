// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

namespace libuasset::object_flag_detail {

/** Persisted export object flag bit marking a class default object. */
inline constexpr std::uint32_t kAuthorableObjectFlagClassDefaultObject = 0x00000010U;

} // namespace libuasset::object_flag_detail
