// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/references.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package_authoring.h"
#include "package/package_authoring_references.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "package-references";

uasset_status invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

uasset_status validate_pure_map(const std::int32_t* values, std::uint32_t count,
                                std::size_t expected, const char* mismatch_message,
                                const char* invalid_message, const char* duplicate_message,
                                std::vector<std::int32_t>& out, uasset_error* error) {
    if (count != expected) {
        return invalid(error, mismatch_message);
    }
    if (count != 0U && values == nullptr) {
        return invalid(error, mismatch_message);
    }
    out.clear();
    if (count == 0U) {
        return UASSET_OK;
    }
    out.assign(values, values + count);
    std::vector<std::uint8_t> seen(expected, 0U);
    for (std::size_t index = 0U; index < out.size(); ++index) {
        const std::int32_t target = out[index];
        if (target < 0) {
            return invalid(error, invalid_message);
        }
        const std::size_t target_index = static_cast<std::size_t>(target);
        if (target_index >= expected) {
            return invalid(error, invalid_message);
        }
        if (seen[target_index] != 0U) {
            return invalid(error, duplicate_message);
        }
        seen[target_index] = 1U;
    }
    return UASSET_OK;
}

} // namespace

extern "C" {

uasset_status uasset_package_scan_references(const uasset_package* package,
                                             uasset_package_reference_coverage_info* out_info,
                                             uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected reference coverage failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return invalid(error, "Package and output info must be non-NULL");
            }
            libuasset::ValueResult<libuasset::PackageReferenceCoverage> coverage =
                libuasset::scan_package_reference_coverage(package->package);
            if (!coverage) {
                set_error(error, coverage.error());
                return status_from_category(coverage.error().category);
            }
            if (!supported_u32_count(coverage->undecoded_payload_count) ||
                !supported_u32_count(coverage->lazy_reference_targets.size())) {
                return make_error_status(
                    error, UASSET_ERROR_INTERNAL, ErrorCategory::internal_error,
                    "Reference coverage count exceeds the public 32-bit field range", GSection);
            }
            uasset_package_reference_coverage_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.payloads_covered = coverage->payloads_covered ? 1U : 0U;
            info.payloads_fully_covered = coverage->payloads_fully_covered ? 1U : 0U;
            info.reserved[0] = 0U;
            info.reserved[1] = 0U;
            info.undecoded_payload_count =
                static_cast<std::uint32_t>(coverage->undecoded_payload_count);
            info.reserved_padding = 0U;
            info.hard_reference_count = coverage->hard_reference_count;
            info.name_reference_count = coverage->name_reference_count;
            info.soft_path_reference_count = coverage->soft_path_reference_count;
            info.lazy_reference_target_count =
                static_cast<std::uint32_t>(coverage->lazy_reference_targets.size());
            info.reserved2 = 0U;
            *out_info = info;
            return UASSET_OK;
        });
}

uasset_status uasset_package_remap_references(uasset_package* package,
                                              const uasset_package_reference_maps* maps,
                                              uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected reference remap failure", [&]() -> uasset_status {
            if (package == nullptr || maps == nullptr) {
                return invalid(error, "Package and reference maps must be non-NULL");
            }
            if (maps->struct_size != sizeof(*maps)) {
                return invalid(error, "Reference maps struct_size is invalid");
            }
            if (maps->reserved != 0U) {
                return invalid(error, "Reference maps reserved field must be zero");
            }
            const libuasset::Package& current = package->package;
            libuasset::PackageReferenceMaps internal;
            const uasset_status names = validate_pure_map(
                maps->names, maps->name_count, current.names.size(),
                "Name map does not match package name table size",
                "Pure reference remap requires every target within its table; -1 removal is "
                "unsupported",
                "Pure reference remap rejects duplicate name targets", internal.names, error);
            if (names != UASSET_OK) {
                return names;
            }
            const uasset_status imports = validate_pure_map(
                maps->imports, maps->import_count, current.imports.size(),
                "Import map does not match package import table size",
                "Pure reference remap requires every target within its table; -1 removal is "
                "unsupported",
                "Pure reference remap rejects duplicate import targets", internal.imports, error);
            if (imports != UASSET_OK) {
                return imports;
            }
            const uasset_status soft_paths = validate_pure_map(
                maps->soft_paths, maps->soft_path_count, current.soft_object_paths.entries.size(),
                "Soft path map does not match package soft path table size",
                "Pure reference remap requires every target within its table; -1 removal is "
                "unsupported",
                "Pure reference remap rejects duplicate soft path targets", internal.soft_paths,
                error);
            if (soft_paths != UASSET_OK) {
                return soft_paths;
            }
            const uasset_status exports = validate_pure_map(
                maps->exports, maps->export_count, current.exports.size(),
                "Export map does not match package export table size",
                "Pure reference remap requires every target within its table; -1 removal is "
                "unsupported",
                "Pure reference remap rejects duplicate export targets", internal.exports, error);
            if (exports != UASSET_OK) {
                return exports;
            }
            libuasset::Package next = current;
            const libuasset::Status status =
                libuasset::remap_package_references(current, next, internal);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            next.modified = true;
            std::swap(package->package, next);
            return UASSET_OK;
        });
}

uasset_status uasset_package_refresh_dependencies(uasset_package* package, uasset_error* error) {
    return guard_c_api_operation(error, GSection, "Unexpected dependency refresh failure",
                                 [&]() -> uasset_status {
                                     if (package == nullptr) {
                                         return invalid(error, "Package must be non-NULL");
                                     }
                                     const libuasset::Status status =
                                         libuasset::refresh_package_dependencies(package->package);
                                     if (!status) {
                                         set_error(error, status.error());
                                         return status_from_category(status.error().category);
                                     }
                                     return UASSET_OK;
                                 });
}

} // extern "C"
