// SPDX-License-Identifier: MPL-2.0

#include "package/package_dependencies.h"

#include "package/package_util.h"

namespace libuasset {

namespace {

/** Reports whether a category already contains name ignoring ASCII case. */
bool contains_name(const std::vector<std::string>& list, const std::string& name) {
    for (const std::string& existing : list) {
        if (object_paths_equal(existing, name)) {
            return true;
        }
    }
    return false;
}

/** Adds source names to target, skipping duplicates across both category lists. */
void append_category(std::vector<std::string>& target, const std::vector<std::string>& source,
                     const PackageDependencyNames& names) {
    for (const std::string& name : source) {
        if (name.empty() || contains_name(names.hard, name) || contains_name(names.soft, name)) {
            continue;
        }
        target.push_back(name);
    }
}

} // namespace

PackageDependencyNames project_package_dependency_names(const PackageDependencySet& set) {
    PackageDependencyNames names;
    append_category(names.hard, set.hard_packages, names);
    append_category(names.hard, set.registry_used_import_packages, names);
    append_category(names.soft, set.soft_package_declarations, names);
    append_category(names.soft, set.soft_object_path_packages, names);
    append_category(names.soft, set.registry_used_soft_packages, names);
    append_category(names.soft, set.registry_extra_packages, names);
    return names;
}

} // namespace libuasset
