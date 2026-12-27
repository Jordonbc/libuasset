// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "package/package.h"

namespace libuasset {

/**
 * Finds one shrink that can preserve every original export offset and the ordinary end tag.
 * Returns no slot for growth, multiple edits, speculative padding, or opaque tail regions.
 */
std::optional<std::size_t>
find_pinned_export_shrink(const Package& package,
                          std::span<const std::span<const std::uint8_t>> payloads);

/**
 * Verifies that the emitted header changed only the selected export's size and script bounds.
 * SavedHash is patched separately after this proof.
 */
Status verify_pinned_shrink_header(const Package& package, const ExportTable& final_exports,
                                   std::size_t index, std::span<const std::uint8_t> header);

} // namespace libuasset
