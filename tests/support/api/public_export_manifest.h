// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_H
#define LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_H

/**
 * Aggregate classification manifest for public C ABI exports.
 *
 * Every declaration prefixed with `UASSET_API` in the public headers under
 * `include/libuasset` must be either listed as swept (invoked while
 * allocation-failure injection is armed by an allocation sweep test) or matched
 * by one explicit allocation-free rule or exact exemption with a technical
 * justification. Exports that match none are reported as pending and fail the
 * coverage test so newly added exports cannot silently bypass allocation-failure
 * verification. The failing test also writes the sorted pending symbol list
 * beside its output path as `<output>.pending-exports.txt` for follow-up
 * classification.
 *
 * Family-owned classifications live in disjoint fragment headers under
 * `tests/support/public_export_manifest_*.h`. Each fragment owns its exact,
 * swept, and rule arrays so parallel sweep work can add entries without
 * conflicts; this header includes every fragment and exposes the aggregates
 * consumed by the coverage test.
 */

#include <array>
#include <cstddef>
#include <vector>

#include "public_export_manifest_assets.h"
#include "public_export_manifest_blueprint.h"
#include "public_export_manifest_core.h"
#include "public_export_manifest_package.h"
#include "public_export_manifest_types.h"
#include "public_export_manifest_world.h"

namespace public_export_manifest {

namespace detail {

/** Appends one fragment array to an aggregate classification list. */
template <typename Entry, std::size_t Size>
void append_fragment(std::vector<Entry>& out, const std::array<Entry, Size>& entries) {
    out.insert(out.end(), entries.begin(), entries.end());
}

} // namespace detail

/** Returns all swept export classifications across every family fragment. */
inline std::vector<ExportClassification> all_swept_exports() {
    std::vector<ExportClassification> exports;
    detail::append_fragment(exports, package_family::GSweptExports);
    detail::append_fragment(exports, package_family::GAuthoringSweptExports);
    detail::append_fragment(exports, blueprint_family::GSweptExports);
    detail::append_fragment(exports, world_family::GSweptExports);
    detail::append_fragment(exports, assets_family::GSweptExports);
    detail::append_fragment(exports, core_family::GSweptExports);
    return exports;
}

/** Returns all exact allocation-free exemptions across every family fragment. */
inline std::vector<ExportClassification> all_exact_allocation_free_exports() {
    std::vector<ExportClassification> exports;
    detail::append_fragment(exports, package_family::GExactAllocationFreeExports);
    detail::append_fragment(exports, blueprint_family::GExactAllocationFreeExports);
    detail::append_fragment(exports, world_family::GExactAllocationFreeExports);
    detail::append_fragment(exports, assets_family::GExactAllocationFreeExports);
    detail::append_fragment(exports, core_family::GExactAllocationFreeExports);
    return exports;
}

/** Returns all allocation-free matching rules across every family fragment. */
inline std::vector<ExportRule> all_allocation_free_rules() {
    std::vector<ExportRule> rules;
    detail::append_fragment(rules, package_family::GAllocationFreeRules);
    detail::append_fragment(rules, blueprint_family::GAllocationFreeRules);
    detail::append_fragment(rules, world_family::GAllocationFreeRules);
    detail::append_fragment(rules, assets_family::GAllocationFreeRules);
    detail::append_fragment(rules, core_family::GAllocationFreeRules);
    return rules;
}

} // namespace public_export_manifest

#endif // LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_H
