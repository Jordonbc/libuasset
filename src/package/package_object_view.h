// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <span>

#include "package/package.h"

namespace libuasset {

/**
 * Non-owning view over the object tables needed for path and metadata resolution.
 *
 * The logical import/export counts drive package-index validation and may come
 * from a decoded summary even when the corresponding table spans are empty.
 * Spans and availability flags report which table bodies were actually loaded.
 */
struct PackageObjectView {
    /** Package summary supplying the package-name fallback. */
    const PackageSummary* summary = nullptr;
    /** Name table used for FName resolution. */
    const NameTable* names = nullptr;
    /** Loaded import entries when imports_available is true. */
    std::span<const ImportEntry> imports;
    /** Loaded export entries when exports_available is true. */
    std::span<const ExportEntry> exports;
    /** Logical import count used for index validation. */
    std::size_t import_count = 0U;
    /** Logical export count used for index validation. */
    std::size_t export_count = 0U;
    /** True when the import table body was loaded. */
    bool imports_available = false;
    /** True when the export table body was loaded. */
    bool exports_available = false;
};

/**
 * Builds an all-present view over a full parsed package.
 *
 * @param package Package whose tables are exposed.
 * @return Non-owning view referencing the package tables.
 */
PackageObjectView make_package_object_view(const Package& package);

} // namespace libuasset
