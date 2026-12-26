#ifndef LIBUASSET_ADVANCED_PACKAGE_ASSET_REGISTRY_H
#define LIBUASSET_ADVANCED_PACKAGE_ASSET_REGISTRY_H

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Returns the effective used-in-game flag for one asset-registry entry.
 *
 * Specifications/17-Asset-Registry.md sections 2-3 specify that when
 * DependencyDataOffset is absent (FileVersionUE4 < 521 or filtered packages)
 * or stored as INDEX_NONE, all ImportUsedInGame and SoftPackageUsedInGame bits
 * default to true while the raw bit arrays are absent. When the dependency
 * record is present, the stored raw bit at entry_index is returned.
 *
 * kind selects ImportUsedInGame or SoftPackageUsedInGame; entry_index is a
 * zero-based index in the package import table or summary soft-package
 * reference list respectively. Raw bitset accessors remain unchanged and only
 * expose stored words. On failure out_used_in_game is unchanged. error may be
 * NULL.
 */
UASSET_API uasset_status uasset_package_get_asset_registry_effective_used_in_game(const uasset_package* package,
                                                                      uasset_asset_registry_bitset kind,
                                                                      uint32_t entry_index,
                                                                      uint8_t* out_used_in_game,
                                                                      uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_ASSET_REGISTRY_H */
