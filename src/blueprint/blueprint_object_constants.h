// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include "blueprint/blueprint_reflected.h"

namespace libuasset::blueprint_reflected::object_kind {

/** Shared private generated-class object-kind values; public ABI parity is tested at the adapter.
 */
inline constexpr std::uint32_t GBlueprintGeneratedClass = blueprint_generated_class;
inline constexpr std::uint32_t GAnimBlueprintGeneratedClass = anim_bp_generated_class;
inline constexpr std::uint32_t GWidgetBlueprintGeneratedClass = widget_bp_generated_class;
static_assert(GBlueprintGeneratedClass == 3U && GAnimBlueprintGeneratedClass == 13U &&
              GWidgetBlueprintGeneratedClass == 14U);

/** Returns whether an object kind is a generated-class object kind. */
inline bool is_generated_class_kind(std::uint32_t kind) noexcept {
    return kind == GBlueprintGeneratedClass || kind == GAnimBlueprintGeneratedClass ||
           kind == GWidgetBlueprintGeneratedClass;
}

} // namespace libuasset::blueprint_reflected::object_kind
