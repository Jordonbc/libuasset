// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <span>

#include "package/package.h"
#include "property/properties.h"

namespace libuasset {

/** Validate a complete offset-independent tagged value against its actual tag type. */
Status prove_reconstructable_tagged_value(const Package& package, const TaggedPropertyTag& tag,
                                          std::span<const std::uint8_t> bytes);

/** Refuse unknown flags, values or offsets anywhere in a complete tagged script. */
Status prove_reconstructable_tagged_stream(const Package& package,
                                           const TaggedPropertyStream& stream,
                                           std::span<const std::uint8_t> script);

/**
 * Prove one exact native CoreUObject.Object export contains only the
 * authoritative complete supported tagged script and its lazy annotation.
 */
Status prove_offset_independent_uobject(const Package& package, const ExportEntry& entry,
                                        std::span<const std::uint8_t> payload);

} // namespace libuasset
