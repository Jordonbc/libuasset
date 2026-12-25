#include <libuasset/libuasset.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "core/blake3.h"
#include "package/package.h"
#include "package/package_util.h"
#include "package/package_writer.h"
#include <libuasset/version.h>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/** Error section for package reference and diagnostic queries. */
constexpr const char* GSection = "package-queries";

} // namespace

extern "C" {

lu_status lu_package_classify_reference(lu_package* package, int32_t package_index,
                                        lu_reference_kind* out_kind, int32_t* out_resolved_index,
                                        lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected reference classification failure", [&]() -> lu_status {
            if (package == nullptr || out_kind == nullptr || out_resolved_index == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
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
                *out_kind = LU_REFERENCE_NULL;
                break;
            case libuasset::PackageIndexKind::local_export:
                *out_kind = LU_REFERENCE_EXPORT;
                break;
            case libuasset::PackageIndexKind::imported_reference:
                *out_kind = LU_REFERENCE_IMPORT;
                break;
            case libuasset::PackageIndexKind::invalid:
                *out_kind = LU_REFERENCE_INVALID;
                break;
            }
            return LU_OK;
        });
}

lu_status lu_object_paths_equal(const char* left, const char* right, uint8_t* out_equal,
                                lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object path comparison failure", [&]() -> lu_status {
            if (left == nullptr || right == nullptr || out_equal == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Both paths and output pointer must be non-NULL");
            }
            *out_equal = libuasset::object_paths_equal(left, right) ? 1U : 0U;
            return LU_OK;
        });
}

lu_status lu_package_resolve_reference(lu_package* package, int32_t package_index,
                                       lu_string* out_path, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected reference path resolution failure", [&]() -> lu_status {
            if (package == nullptr || out_path == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            libuasset::ValueResult<std::string> path =
                libuasset::resolve_object_path(package->package, package_index);
            if (!path) {
                set_error(error, path.error());
                return status_from_category(path.error().category);
            }
            return make_lu_string(*path, out_path, error);
        });
}

lu_status lu_package_get_export_path(lu_package* package, uint32_t export_index,
                                     lu_string* out_path, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export path resolution failure", [&]() -> lu_status {
            if (package == nullptr || out_path == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            libuasset::ValueResult<std::string> path =
                libuasset::resolve_export_object_path(package->package, export_index);
            if (!path) {
                set_error(error, path.error());
                return status_from_category(path.error().category);
            }
            return make_lu_string(*path, out_path, error);
        });
}

lu_status lu_package_find_export_by_path(lu_package* package, const char* path, uint8_t* out_found,
                                         uint32_t* out_export_index, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export path lookup failure", [&]() -> lu_status {
            if (package == nullptr || path == nullptr || out_found == nullptr ||
                out_export_index == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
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
            return LU_OK;
        });
}

uint32_t lu_package_depends_export_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.depends_map.export_dependencies.size());
}

uint32_t lu_package_depends_count(lu_package* package, uint32_t export_index, lu_error* error) {
    uint32_t count = 0U;
    const lu_status status = guard_c_api_operation(
        error, GSection, "Unexpected dependency count query failure", [&]() -> lu_status {
            if (package == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package must be non-NULL");
            }
            if (export_index >= package->package.depends_map.export_dependencies.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Export dependency index is out of range");
            }
            count = static_cast<uint32_t>(
                package->package.depends_map.export_dependencies[export_index].size());
            return LU_OK;
        });
    return status == LU_OK ? count : 0U;
}

lu_status lu_package_get_depends(lu_package* package, uint32_t export_index,
                                 uint32_t dependency_index, int32_t* out_package_index,
                                 lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected dependency query failure", [&]() -> lu_status {
            if (package == nullptr || out_package_index == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointer must be non-NULL");
            }
            if (export_index >= package->package.depends_map.export_dependencies.size() ||
                dependency_index >=
                    package->package.depends_map.export_dependencies[export_index].size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Dependency index is out of range");
            }
            *out_package_index =
                package->package.depends_map.export_dependencies[export_index][dependency_index];
            return LU_OK;
        });
}

uint32_t lu_package_soft_package_reference_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.soft_package_references.references.size());
}

lu_status lu_package_get_soft_package_reference(lu_package* package, uint32_t index,
                                                lu_name_ref* out_name, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected soft package reference query failure", [&]() -> lu_status {
            if (package == nullptr || out_name == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output name must be non-NULL");
            }
            if (index >= package->package.soft_package_references.references.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Soft package reference index is out of range");
            }
            const libuasset::NameRef reference =
                package->package.soft_package_references.references[index];
            *out_name = lu_name_ref{reference.index, reference.number};
            return LU_OK;
        });
}

uint32_t lu_package_soft_object_path_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.soft_object_paths.entries.size());
}

lu_status lu_package_get_soft_object_path(lu_package* package, uint32_t index, lu_string* out_path,
                                          lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected soft object path query failure", [&]() -> lu_status {
            if (package == nullptr || out_path == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            if (index >= package->package.soft_object_paths.entries.size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Soft object path index is out of range");
            }
            const std::string path = format_soft_object_path(
                package->package, package->package.soft_object_paths.entries[index]);
            return make_lu_string(path, out_path, error);
        });
}

uint32_t lu_package_diagnostic_count(lu_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.diagnostics.items().size());
}

lu_status lu_package_get_diagnostic(lu_package* package, uint32_t index, lu_severity* out_severity,
                                    lu_string* out_message, lu_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected diagnostic query failure", [&]() -> lu_status {
            if (package == nullptr || out_severity == nullptr || out_message == nullptr) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            if (index >= package->package.diagnostics.items().size()) {
                return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Diagnostic index is out of range");
            }
            const libuasset::Diagnostic& diagnostic = package->package.diagnostics.items()[index];
            lu_severity severity = LU_SEVERITY_ERROR;
            if (diagnostic.severity == libuasset::Severity::info) {
                severity = LU_SEVERITY_INFO;
            } else if (diagnostic.severity == libuasset::Severity::warning) {
                severity = LU_SEVERITY_WARNING;
            }
            const lu_status status = make_lu_string(diagnostic.message, out_message, error);
            if (status != LU_OK) {
                return status;
            }
            *out_severity = severity;
            return LU_OK;
        });
}

} // extern "C"
