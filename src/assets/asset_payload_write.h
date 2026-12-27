// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset::asset_write_detail {

/** Rejects cooked, filtered and unversioned package states for semantic asset writes. */
Status require_versioned_editor_package(const Package& package);

/** Finds an existing conventional None FName reference in the package table. */
Status find_none_reference(const Package& package, NameRef& out);

/** Validates common lazy-marker fields used by plain asset payload descriptors. */
Status validate_lazy_marker_fields(bool is_class_default_object, bool has_lazy_guid,
                                   std::span<const std::uint32_t> lazy_guid_words);

/** Composes one complete UObject-family payload through the standard object framing. */
ValueResult<std::vector<std::uint8_t>> compose_asset_object_payload(
    const Package& package, std::span<const std::uint8_t> script, bool include_lazy_marker,
    bool has_lazy_guid, const std::array<std::uint32_t, 4>& lazy_guid_words,
    std::span<const std::uint8_t> prefix, std::span<const std::uint8_t> tail);

} // namespace libuasset::asset_write_detail
