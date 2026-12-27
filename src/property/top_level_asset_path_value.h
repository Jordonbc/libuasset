// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include "core/error.h"
#include "package/package.h"
#include "property/typed_property_access.h"

namespace libuasset::property_detail {

/** Presence bit for a stored PackageName member. */
inline constexpr std::uint32_t GTopLevelAssetPathPackageName = 1U << 0;
/** Presence bit for a stored AssetName member. */
inline constexpr std::uint32_t GTopLevelAssetPathAssetName = 1U << 1;

/** Decoded stock CoreUObject FTopLevelAssetPath members. */
struct DecodedTopLevelAssetPath {
    std::uint32_t present = 0U;
    NameRef package_name;
    NameRef asset_name;
};

/**
 * Decodes one stock TopLevelAssetPath property by ordinal in a bounded stream.
 *
 * Only exact PackageName and AssetName children are interpreted; unknown
 * well-framed children are not read. Both supported members must be plain
 * NameProperty tags, and duplicate or array-indexed members are rejected.
 * The package is not modified.
 *
 * @param package Source package supplying payload, names and versions.
 * @param range Caller-declared tagged stream range.
 * @param ordinal Root-stream property ordinal.
 * @return Decoded members or an error; framing errors are malformed_property.
 */
ValueResult<DecodedTopLevelAssetPath> read_top_level_asset_path_property(const Package& package,
                                                                         PropertyStreamRange range,
                                                                         std::uint32_t ordinal);

} // namespace libuasset::property_detail
