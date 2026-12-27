// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "package/package.h"

namespace libuasset {

/**
 * Appends one export through the transactional append service.
 *
 * Selects the loaded-append proof contract from package state, snapshots the
 * export-table transaction state, and delegates validation and mutation to
 * Package::add_export. On failure or exception after partial mutation the
 * snapshot is restored before the error is returned or rethrown.
 *
 * @param package Package to mutate.
 * @param entry New export metadata.
 * @param payload New export payload bytes.
 * @return Appended export index or structured failure error.
 */
ValueResult<std::uint32_t> append_export_entry(Package& package, const ExportEntry& entry,
                                               std::span<const std::uint8_t> payload);

} // namespace libuasset
