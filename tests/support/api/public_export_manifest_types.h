// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_TYPES_H
#define LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_TYPES_H

/**
 * Shared manifest entry types for public C ABI export classification fragments.
 *
 * Fragment headers under `tests/support/public_export_manifest_*.h` own their
 * family's exact, swept, and rule arrays. The master
 * `public_export_manifest.h` includes every fragment and exposes the aggregate
 * classification consumed by the coverage test.
 */

namespace public_export_manifest {

/** Relates one public export symbol to its allocation-failure classification. */
struct ExportClassification {
    const char* name;
    const char* justification;
};

/** Matches public export names by return type, prefix and/or suffix. */
struct ExportRule {
    const char* return_type;
    const char* prefix;
    const char* suffix;
    const char* justification;
};

} // namespace public_export_manifest

#endif // LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_TYPES_H
