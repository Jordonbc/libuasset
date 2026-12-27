// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <optional>
#include <string>

#include "package/package.h"
#include "package/package_util.h"

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/** Error section for package reference and diagnostic queries. */
constexpr const char* GSection = "package-queries";

} // namespace

extern "C" {

uasset_status uasset_package_classify_reference(uasset_package* package, int32_t package_index,
                                                uasset_reference_kind* out_kind,
                                                int32_t* out_resolved_index, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected reference classification failure", [&]() -> uasset_status {
            if (package == nullptr || out_kind == nullptr || out_resolved_index == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const libuasset::PackageIndexClassification classification =
                libuasset::classify_package_index(
                    package_index,
                    static_cast<std::int32_t>(package->package.exports.entries().size()),
                    static_cast<std::int32_t>(package->package.imports.entries().size()));
            *out_resolved_index = classification.resolved_index;
            switch (classification.kind) {
            case libuasset::PackageIndexKind::null_reference:
                *out_kind = UASSET_REFERENCE_NULL;
                break;
            case libuasset::PackageIndexKind::local_export:
                *out_kind = UASSET_REFERENCE_EXPORT;
                break;
            case libuasset::PackageIndexKind::imported_reference:
                *out_kind = UASSET_REFERENCE_IMPORT;
                break;
            case libuasset::PackageIndexKind::invalid:
                *out_kind = UASSET_REFERENCE_INVALID;
                break;
            }
            return UASSET_OK;
        });
}

uasset_status uasset_object_paths_equal(const char* left, const char* right, uint8_t* out_equal,
                                        uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object path comparison failure", [&]() -> uasset_status {
            if (left == nullptr || right == nullptr || out_equal == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Both paths and output pointer must be non-NULL");
            }
            *out_equal = libuasset::object_paths_equal(left, right) ? 1U : 0U;
            return UASSET_OK;
        });
}

uasset_status uasset_package_resolve_reference(uasset_package* package, int32_t package_index,
                                               uasset_string* out_path, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected reference path resolution failure", [&]() -> uasset_status {
            if (package == nullptr || out_path == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            libuasset::ValueResult<std::string> path =
                libuasset::resolve_object_path(package->package, package_index);
            if (!path) {
                set_error(error, path.error());
                return status_from_category(path.error().category);
            }
            return make_uasset_string(*path, out_path, error);
        });
}

uasset_status uasset_package_get_export_path(uasset_package* package, uint32_t export_index,
                                             uasset_string* out_path, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export path resolution failure", [&]() -> uasset_status {
            if (package == nullptr || out_path == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            libuasset::ValueResult<std::string> path =
                libuasset::resolve_export_object_path(package->package, export_index);
            if (!path) {
                set_error(error, path.error());
                return status_from_category(path.error().category);
            }
            return make_uasset_string(*path, out_path, error);
        });
}

uasset_status uasset_package_find_export_by_path(uasset_package* package, const char* path,
                                                 uint8_t* out_found, uint32_t* out_export_index,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export path lookup failure", [&]() -> uasset_status {
            if (package == nullptr || path == nullptr || out_found == nullptr ||
                out_export_index == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package, path and outputs must be non-NULL");
            }
            libuasset::ValueResult<std::optional<uint32_t>> found =
                libuasset::find_export_index_by_path(package->package, path);
            if (!found) {
                set_error(error, found.error());
                return status_from_category(found.error().category);
            }
            if (*found) {
                *out_export_index = **found;
                *out_found = 1U;
            } else {
                *out_found = 0U;
            }
            return UASSET_OK;
        });
}

uint32_t uasset_package_diagnostic_count(uasset_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.diagnostics.items().size());
}

uasset_status uasset_package_get_diagnostic(uasset_package* package, uint32_t index,
                                            uasset_severity* out_severity,
                                            uasset_string* out_message, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected diagnostic query failure", [&]() -> uasset_status {
            if (package == nullptr || out_severity == nullptr || out_message == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            if (index >= package->package.diagnostics.items().size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Diagnostic index is out of range");
            }
            const libuasset::Diagnostic& diagnostic = package->package.diagnostics.items()[index];
            uasset_severity severity = UASSET_SEVERITY_ERROR;
            if (diagnostic.severity == libuasset::Severity::info) {
                severity = UASSET_SEVERITY_INFO;
            } else if (diagnostic.severity == libuasset::Severity::warning) {
                severity = UASSET_SEVERITY_WARNING;
            }
            const uasset_status status = make_uasset_string(diagnostic.message, out_message, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_severity = severity;
            return UASSET_OK;
        });
}

} // extern "C"
