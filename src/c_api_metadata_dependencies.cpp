#include "libuasset/libuasset.h"

#include <cstdint>
#include <cstring>
#include <new>
#include <vector>

#include "package.h"
#include "c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/**
 * Selects the aggregated dependency name list for a public class.
 *
 * @param set Aggregated dependency set.
 * @param kind Requested dependency class.
 * @return Pointer to the list, or nullptr for an invalid class.
 */
const std::vector<std::string>* select_dependency_names(
    const libuasset::PackageDependencySet& set, lu_dependency_class kind) {
    switch (kind) {
    case LU_DEPENDENCY_HARD:
        return &set.hard_packages;
    case LU_DEPENDENCY_SOFT_PACKAGE_DECLARATION:
        return &set.soft_package_declarations;
    case LU_DEPENDENCY_SOFT_OBJECT_PATH:
        return &set.soft_object_path_packages;
    case LU_DEPENDENCY_REGISTRY_USED_IMPORT:
        return &set.registry_used_import_packages;
    case LU_DEPENDENCY_REGISTRY_USED_SOFT_PACKAGE:
        return &set.registry_used_soft_packages;
    case LU_DEPENDENCY_REGISTRY_EXTRA:
        return &set.registry_extra_packages;
    }
    return nullptr;
}

lu_status dependency_allocation_error(lu_error* error) {
    return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                             "Failed to allocate dependency result", "dependencies");
}

} // namespace

extern "C" {

uint32_t lu_package_dependency_count(const lu_package* package, lu_dependency_class kind) try {
    if (package == nullptr) {
        return 0U;
    }
    const libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package->package);
    if (!set) {
        return 0U;
    }
    const std::vector<std::string>* names = select_dependency_names(*set, kind);
    return names == nullptr ? 0U : static_cast<uint32_t>(names->size());
} catch (...) {
    return 0U;
}

lu_status lu_package_get_dependency(const lu_package* package, lu_dependency_class kind,
                                    uint32_t index, lu_string* out_package_name,
                                    lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_package_name == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output string must be non-NULL");
    }
    const libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package->package);
    if (!set) {
        set_error(error, set.error());
        return status_from_category(set.error().category);
    }
    const std::vector<std::string>* names = select_dependency_names(*set, kind);
    if (names == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Dependency class is invalid");
    }
    if (index >= names->size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Dependency index is out of range");
    }
    return make_lu_string((*names)[index], out_package_name, error);
} catch (const std::bad_alloc&) {
    return dependency_allocation_error(error);
} catch (...) {
    return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                             "Unexpected failure reading dependency", "dependencies");
}

uint32_t lu_package_dependency_edge_count(const lu_package* package) try {
    if (package == nullptr) {
        return 0U;
    }
    const libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package->package);
    return set ? static_cast<uint32_t>(set->preload_edges.size()) : 0U;
} catch (...) {
    return 0U;
}

lu_status lu_package_get_dependency_edge(const lu_package* package, uint32_t index,
                                         lu_dependency_edge_info* out_info,
                                         lu_string* out_target_package_name,
                                         lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr || out_target_package_name == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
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
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Dependency edge index is out of range");
    }
    const libuasset::PackagePreloadDependencyEdge& edge = set->preload_edges[index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_dependency_edge_info));
    out_info->source_export_index = edge.source_export_index;
    out_info->category = edge.category;
    out_info->target_package_index = edge.target_package_index;
    return make_lu_string(edge.target_package_name, out_target_package_name, error);
} catch (const std::bad_alloc&) {
    return dependency_allocation_error(error);
} catch (...) {
    return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                             "Unexpected failure reading dependency edge", "dependencies");
}

} // extern "C"
