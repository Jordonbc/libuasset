#pragma once

// Synthetic metadata-rich package fixture built independently from the static
// specifications in UnrealPackageFormat/Specifications. This file does not
// include or call production libuasset code.

#include <cstdint>
#include <vector>

namespace test_fixtures {

/**
 * Builds a synthetic UE5.9 uncooked package with rich metadata sections:
 * asset exports, tagged ParentClass/GeneratedClass properties, asset registry
 * tags, package metadata, searchable names, a thumbnail, world tile info,
 * preload dependencies, engine versions and an empty v2 package trailer.
 *
 * @return Serialized package bytes.
 */
std::vector<std::uint8_t> build_metadata_rich_package();

} // namespace test_fixtures
