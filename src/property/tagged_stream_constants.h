// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include "format/binary_types.h"

namespace libuasset {

/** Property tag flag bits shared by tagged stream encoders and proofs. */
inline constexpr std::uint8_t GTagFlagHasArrayIndex = 0x01U;
inline constexpr std::uint8_t GTagFlagHasPropertyGuid = 0x02U;
inline constexpr std::uint8_t GTagFlagHasExtensions = 0x04U;
inline constexpr std::uint8_t GTagFlagHasBinaryOrNativeSerialize = 0x08U;
inline constexpr std::uint8_t GTagFlagBoolTrue = 0x10U;
inline constexpr std::uint8_t GTagFlagSkippedSerialize = 0x20U;
inline constexpr std::uint8_t GTagFlagUnknownMask = 0xC0U;

/** Property extension mask bits. */
inline constexpr std::uint8_t GExtensionMaskReserved = 0x01U;
inline constexpr std::uint8_t GExtensionMaskOverridable = 0x02U;
inline constexpr std::uint8_t GExtensionMaskExternalObjects = 0x04U;
inline constexpr std::uint8_t GExtensionMaskKnown = 0x06U;

/** Root class-control mask bits. */
inline constexpr std::uint8_t GRootControlMaskOverridden = 0x02U;
/** Maximum valid OverriddenPropertyOperation value. */
inline constexpr std::uint8_t GMaxOverriddenPropertyOperation = 6U;

/** True when a legacy extra NameRef names a real entry rather than None. */
inline bool tagged_has_extra_name(const NameTable& names, const NameRef& ref) noexcept {
    return !ref.is_none_index() && !names.is_none(ref);
}

} // namespace libuasset
