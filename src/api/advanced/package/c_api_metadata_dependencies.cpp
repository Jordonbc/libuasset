// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/**
 * Selects the aggregated dependency name list for a public class.
 *
 * Accepts raw storage bits so invalid C ABI enum values are rejected without an
 * enum load.
 *
 * @param set Aggregated dependency set.
 * @param kind_bits Raw storage representation of the requested dependency class.
 * @return Pointer to the list, or nullptr for an invalid class.
 */
const std::vector<std::string>*
select_dependency_names(const libuasset::PackageDependencySet& set,
                        std::underlying_type_t<uasset_dependency_class> kind_bits) {
    using DependencyClassBits = std::underlying_type_t<uasset_dependency_class>;
    switch (kind_bits) {
    case static_cast<DependencyClassBits>(UASSET_DEPENDENCY_HARD):
        return &set.hard_packages;
    case static_cast<DependencyClassBits>(UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION):
        return &set.soft_package_declarations;
    case static_cast<DependencyClassBits>(UASSET_DEPENDENCY_SOFT_OBJECT_PATH):
        return &set.soft_object_path_packages;
    case static_cast<DependencyClassBits>(UASSET_DEPENDENCY_REGISTRY_USED_IMPORT):
        return &set.registry_used_import_packages;
    case static_cast<DependencyClassBits>(UASSET_DEPENDENCY_REGISTRY_USED_SOFT_PACKAGE):
        return &set.registry_used_soft_packages;
    case static_cast<DependencyClassBits>(UASSET_DEPENDENCY_REGISTRY_EXTRA):
        return &set.registry_extra_packages;
    }
    return nullptr;
}

uasset_status dependency_allocation_error(uasset_error* error) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Failed to allocate dependency result",
                             "dependencies");
}

} // namespace

extern "C" {

uint32_t uasset_package_dependency_count(const uasset_package* package,
                                         uasset_dependency_class kind) try {
    if (package == nullptr) {
        return 0U;
    }
    const libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package->package);
    if (!set) {
        return 0U;
    }
    const std::underlying_type_t<uasset_dependency_class> kind_bits = enum_storage_bits(kind);
    const std::vector<std::string>* names = select_dependency_names(*set, kind_bits);
    return names == nullptr ? 0U : static_cast<uint32_t>(names->size());
} catch (...) {
    return 0U;
}

uasset_status uasset_package_get_dependency(const uasset_package* package,
                                            uasset_dependency_class kind, uint32_t index,
                                            uasset_string* out_package_name,
                                            uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (package == nullptr || out_package_name == nullptr) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output string must be non-NULL");
    }
    const libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package->package);
    if (!set) {
        set_error(error, set.error());
        return status_from_category(set.error().category);
    }
    const std::underlying_type_t<uasset_dependency_class> kind_bits = enum_storage_bits(kind);
    const std::vector<std::string>* names = select_dependency_names(*set, kind_bits);
    if (names == nullptr) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Dependency class is invalid");
    }
    if (index >= names->size()) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Dependency index is out of range");
    }
    return make_uasset_string((*names)[index], out_package_name, error);
} catch (const std::bad_alloc&) {
    return dependency_allocation_error(error);
} catch (...) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Unexpected failure reading dependency",
                             "dependencies");
}

uint32_t uasset_package_dependency_edge_count(const uasset_package* package) try {
    if (package == nullptr) {
        return 0U;
    }
    const libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package->package);
    return set ? static_cast<uint32_t>(set->preload_edges.size()) : 0U;
} catch (...) {
    return 0U;
}

uasset_status uasset_package_get_dependency_edge(const uasset_package* package, uint32_t index,
                                                 uasset_dependency_edge_info* out_info,
                                                 uasset_string* out_target_package_name,
                                                 uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr || out_target_package_name == nullptr) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    const libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package->package);
    if (!set) {
        set_error(error, set.error());
        return status_from_category(set.error().category);
    }
    if (index >= set->preload_edges.size()) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Dependency edge index is out of range");
    }
    const libuasset::PackagePreloadDependencyEdge& edge = set->preload_edges[index];
    uasset_dependency_edge_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.source_export_index = edge.source_export_index;
    info.category = edge.category;
    info.target_package_index = edge.target_package_index;
    const uasset_status status =
        make_uasset_string(edge.target_package_name, out_target_package_name, error);
    if (status != UASSET_OK) {
        return status;
    }
    *out_info = info;
    return UASSET_OK;
} catch (const std::bad_alloc&) {
    return dependency_allocation_error(error);
} catch (...) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                             "Unexpected failure reading dependency edge", "dependencies");
}

} // extern "C"
