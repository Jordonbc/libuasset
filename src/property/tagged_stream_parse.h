// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "core/versioning.h"
#include "package/package_tables.h"
#include "property/properties.h"

namespace libuasset {

/** Parses a complete tagged stream that must consume every byte and end at None. */
ValueResult<TaggedPropertyStream>
parse_exact_tagged_stream(std::span<const std::uint8_t> bytes, bool class_stream,
                          const VersionView& versions, const NameTable& names,
                          const ParseLimits& limits, bool swapped, std::string_view section = {});

} // namespace libuasset
