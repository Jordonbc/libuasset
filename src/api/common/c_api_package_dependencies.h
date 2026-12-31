// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <libuasset/libuasset.h>

#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_dependencies.h"

/** Owned dependency snapshot exposed as an opaque public handle. */
struct uasset_dependency_snapshot {
    std::vector<std::string> hard;
    std::vector<std::string> soft;
    std::array<std::vector<std::string>, libuasset::GDependencyClassCount> dependency_classes;
    std::vector<libuasset::DependencyRecord> records;
};

namespace libuasset::c_api_detail {

/**
 * Collects a package dependency set and converts a failure to a public status.
 *
 * On failure the internal error is copied into the public error and its
 * category mapped to a public status; on success the continuation receives the
 * collected set directly without an intermediate copy.
 *
 * @tparam OnSuccess Callable invoked with the collected set returning
 *         uasset_status.
 * @param package Public package handle; caller must have verified it is non-NULL.
 * @param error Optional public error output.
 * @param on_success Continuation invoked with the collected dependency set.
 * @return UASSET_OK or the continuation status on success, or the mapped
 *         failure status.
 */
template <typename OnSuccess>
inline uasset_status collect_dependency_set_status(const uasset_package* package,
                                                   uasset_error* error, OnSuccess&& on_success) {
    ValueResult<PackageDependencySet> set = collect_package_dependencies(package->package);
    if (!set) {
        set_error(error, set.error());
        return status_from_category(set.error().category);
    }
    return on_success(*set);
}

/**
 * Publishes the dependency name at an in-range index as a public string.
 *
 * Returns the invalid-argument failure for an out-of-range index without
 * touching the output; otherwise delegates to the shared string allocator.
 *
 * @param names Ordered dependency names to index into.
 * @param index Caller-supplied dependency index.
 * @param out_package_name Receives the allocated package name string.
 * @param section Section name recorded on the out-of-range failure.
 * @param error Optional public error output.
 * @return UASSET_OK or an invalid-argument or allocation failure status.
 */
inline uasset_status copy_dependency_name_at(const std::vector<std::string>& names,
                                             std::uint32_t index, uasset_string* out_package_name,
                                             const char* section, uasset_error* error) {
    if (index >= names.size()) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Dependency index is out of range", section);
    }
    return make_uasset_string(names[index], out_package_name, error);
}

} // namespace libuasset::c_api_detail
