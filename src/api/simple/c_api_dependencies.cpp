// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_package_dependencies.h"
#include "package/package.h"
#include "package/package_dependencies.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/** Error section for simple package dependency inspection. */
constexpr const char* GSection = "package-dependencies";

/** Selects the dependency name list for a validated category. */
const std::vector<std::string>*
select_names(const uasset_dependency_snapshot& snapshot,
             std::underlying_type_t<uasset_dependency_category> bits) {
    using CategoryBits = std::underlying_type_t<uasset_dependency_category>;
    switch (bits) {
    case static_cast<CategoryBits>(UASSET_DEPENDENCY_CATEGORY_HARD):
        return &snapshot.hard;
    case static_cast<CategoryBits>(UASSET_DEPENDENCY_CATEGORY_SOFT):
        return &snapshot.soft;
    }
    return nullptr;
}

uasset_status invalid_argument(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

} // namespace

extern "C" {

uasset_status uasset_package_read_dependencies(const uasset_package* package,
                                               uasset_dependency_snapshot** out_snapshot,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package dependency failure", [&]() -> uasset_status {
            if (package == nullptr || out_snapshot == nullptr || *out_snapshot != nullptr) {
                return invalid_argument(error, "Package and output snapshot must be non-NULL");
            }
            return collect_dependency_set_status(
                package, error, [&](const libuasset::PackageDependencySet& set) -> uasset_status {
                    libuasset::PackageDependencyNames names =
                        libuasset::project_package_dependency_names(set);
                    std::unique_ptr<uasset_dependency_snapshot> built =
                        std::make_unique<uasset_dependency_snapshot>();
                    built->hard = std::move(names.hard);
                    built->soft = std::move(names.soft);
                    built->dependency_classes[0] = set.hard_packages;
                    built->dependency_classes[1] = set.soft_package_declarations;
                    built->dependency_classes[2] = set.soft_object_path_packages;
                    built->dependency_classes[3] = set.registry_used_import_packages;
                    built->dependency_classes[4] = set.registry_used_soft_packages;
                    built->dependency_classes[5] = set.registry_extra_packages;
                    *out_snapshot = built.release();
                    return UASSET_OK;
                });
        });
}

void uasset_dependency_snapshot_release(uasset_dependency_snapshot* snapshot) {
    delete snapshot;
}

uint32_t uasset_dependency_snapshot_count(const uasset_dependency_snapshot* snapshot,
                                          uasset_dependency_category category) {
    if (snapshot == nullptr) {
        return 0U;
    }
    const std::vector<std::string>* names = select_names(*snapshot, enum_storage_bits(category));
    return names == nullptr ? 0U : static_cast<uint32_t>(names->size());
}

uasset_status uasset_dependency_snapshot_get(const uasset_dependency_snapshot* snapshot,
                                             uasset_dependency_category category, uint32_t index,
                                             uasset_string* out_package_name, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected dependency snapshot failure", [&]() -> uasset_status {
            if (snapshot == nullptr || out_package_name == nullptr) {
                return invalid_argument(error, "Snapshot and output package name must be non-NULL");
            }
            const std::vector<std::string>* names =
                select_names(*snapshot, enum_storage_bits(category));
            if (names == nullptr) {
                return invalid_argument(error, "Dependency category is invalid");
            }
            return copy_dependency_name_at(*names, index, out_package_name, GSection, error);
        });
}

} // extern "C"
