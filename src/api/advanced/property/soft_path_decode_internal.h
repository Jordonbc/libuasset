// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/libuasset.h>

#include "core/error.h"
#include "core/versioning.h"
#include "package/package_tables.h"

namespace libuasset {

struct Package;

} // namespace libuasset

namespace libuasset::c_api_detail {

/**
 * Exports one decoded internal soft-object-path value into public metadata.
 *
 * Fills encoding, table_index, stored component references/strings, wire
 * compatibility flags and rendered path. The caller owns any allocated strings
 * in out; on error the operation leaves no partially allocated strings.
 *
 * @param package Source package supplying the name table.
 * @param path Parsed internal soft-object-path value.
 * @param table_index Soft-object-path table index, or -1 for inline storage.
 * @param versions Stored package versions controlling compatibility flags.
 * @param out Receives decoded public fields.
 * @param error Optional error output.
 * @return UASSET_OK or an error status.
 */
uasset_status export_soft_path_decoded(const Package& package, const SoftObjectPath& path,
                                       std::int32_t table_index, const VersionView& versions,
                                       uasset_soft_path_decoded& out, uasset_error* error);

} // namespace libuasset::c_api_detail
