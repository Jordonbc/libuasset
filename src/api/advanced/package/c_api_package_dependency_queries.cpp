// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <string>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/** Error section for package reference and diagnostic queries. */
constexpr const char* GSection = "package-queries";

} // namespace

extern "C" {

uint32_t uasset_package_depends_export_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.depends_map.export_dependencies.size());
}

uint32_t uasset_package_depends_count(uasset_package* package, uint32_t export_index,
                                      uasset_error* error) {
    uint32_t count = 0U;
    const uasset_status status = guard_c_api_operation(
        error, GSection, "Unexpected dependency count query failure", [&]() -> uasset_status {
            if (package == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package must be non-NULL");
            }
            if (export_index >= package->package.depends_map.export_dependencies.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Export dependency index is out of range");
            }
            count = static_cast<uint32_t>(
                package->package.depends_map.export_dependencies[export_index].size());
            return UASSET_OK;
        });
    return status == UASSET_OK ? count : 0U;
}

uasset_status uasset_package_get_depends(uasset_package* package, uint32_t export_index,
                                         uint32_t dependency_index, int32_t* out_package_index,
                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected dependency query failure", [&]() -> uasset_status {
            if (package == nullptr || out_package_index == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointer must be non-NULL");
            }
            if (export_index >= package->package.depends_map.export_dependencies.size() ||
                dependency_index >=
                    package->package.depends_map.export_dependencies[export_index].size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Dependency index is out of range");
            }
            *out_package_index =
                package->package.depends_map.export_dependencies[export_index][dependency_index];
            return UASSET_OK;
        });
}

uint32_t uasset_package_soft_package_reference_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.soft_package_references.references.size());
}

uasset_status uasset_package_get_soft_package_reference(uasset_package* package, uint32_t index,
                                                        uasset_name_ref* out_name,
                                                        uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected soft package reference query failure", [&]() -> uasset_status {
            if (package == nullptr || out_name == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output name must be non-NULL");
            }
            if (index >= package->package.soft_package_references.references.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Soft package reference index is out of range");
            }
            const libuasset::NameRef reference =
                package->package.soft_package_references.references[index];
            *out_name = uasset_name_ref{reference.index, reference.number};
            return UASSET_OK;
        });
}

uint32_t uasset_package_soft_object_path_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.soft_object_paths.entries.size());
}

uasset_status uasset_package_get_soft_object_path(uasset_package* package, uint32_t index,
                                                  uasset_string* out_path, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected soft object path query failure", [&]() -> uasset_status {
            if (package == nullptr || out_path == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output string must be non-NULL");
            }
            if (index >= package->package.soft_object_paths.entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Soft object path index is out of range");
            }
            const std::string path = libuasset::format_soft_object_path(
                package->package, package->package.soft_object_paths.entries[index]);
            return make_uasset_string(path, out_path, error);
        });
}

} // extern "C"
